#include "session/hostSession.h"

#include "session/fullColour.h"
#include "session/hostPairing.h"
#include "session/hostSound.h"
#include "session/line.h"
#include "session/mediaEnd.h"
#include "session/thread.h"
#include "session/titleAtService.h"
#include "transport/door.h"
#include "transport/sleeper.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <new>
#include <optional>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint64_t DOOR_US     = 100000;  // so long an app may wait at a door until somebody looks, half of it with two doors
constexpr uint64_t GREETING_US = 2000000; // for the first word of an app that was let in
constexpr uint64_t MEETING_US  = 3000000; // for the rest of what is said before the first picture
constexpr uint64_t LISTEN_US   = 10000;   // so late may go out what the pads, the menu and the emulator want of the connection
constexpr uint64_t SECOND_US   = 1000000;
constexpr uint64_t INPUT_US    = 5000000; // so long stays what presses took
constexpr uint64_t SAID_US     = 3000000; // and what the app said of itself, which comes each second
constexpr uint64_t HELD_US     = 200;     // so long between asking for datagrams and having sent them is usual

constexpr bool IsSet(const Address& a) {
	return a.family != Family::None;
}

} // namespace

struct HostSession::Inside {
	// The emulator's side.
	HostPictures pictures;
	HostSound    sound;
	HostOverlay  overlay;
	HostPads     pads;

	HostSettings                  settings; // the doors look at its secret
	FirstMessages                 answered; // stays from one Begin to the next
	std::array<KytyLink::Door, 2> doors;
	std::atomic<bool>             over {false}; // for all threads
	std::atomic<bool>             turns {false}; // the door's thread ends, and nobody else: there will be other doors

	std::mutex               pairing_mutex; // for settings.pairing and this: the connection's thread uses it while the doors may change
	std::optional<PublicKey> present;       // who is connected, by its key

	std::mutex mutex; // for these
	HostStatus status;
	HostOffer  offer;
	bool       offered = false; // another one than was agreed on
	Close      why;             // the app is to go, or all of it is over
	bool       send_away = false;
	uint64_t   input_at  = 0; // HostStatus::input
	uint64_t   said_at   = 0; // and app_says
	FullColour full_colour;           // whether the network carries it
	bool       may_be_full = false;   // nothing else is against it
	uint32_t   pace        = 0;       // of the title, for Settle
	std::optional<NetworkFigures> tells; // for the app, from the datagrams' thread to the connection's
	std::optional<uint8_t>        place; // the same from the emulator: which player it is now (AppIs)
	TvShows                       tv      = TvShows::NotSaid; // and what the TV shows (TvIs)
	TvShows                       tv_wish = TvShows::NotSaid; // the app's player's (TakeTvWish)
	TvShows                       said_tv = TvShows::NotSaid; // what the app was told last. The connection's thread alone

	// One app's. The door's thread fills them in before the connection's thread begins, and looks at them again after it has ended.
	std::unique_ptr<Line>     line;
	std::unique_ptr<MediaEnd> media;
	Address                   app_address;
	Address                   local;
	AppCan                    app;
	uint32_t                  connections = 0;
	std::atomic<bool>         there {false}; // the connection's thread runs
	std::atomic<bool>         leaving {false};  // it has only its goodbye to say
	std::atomic<bool>         replaced {false};
	std::atomic<bool>         media_over {false};

	Thread door_thread;
	Thread line_thread;
	Thread media_thread;

	void Wait();
	void LetIn(std::unique_ptr<Line> caller, const Address& from, std::span<const uint8_t> greeting = {});
	bool OpenDoors(Error& error);
	void Change(HostPairing* pairing);
	bool IsKnown(const PublicKey& device);
	void Came(const PublicKey* device);
	void Went(const PublicKey* device, bool was_there);
	void Left(const PublicKey& device);
	void Connection();
	void Datagrams();
	bool Agree(Agreement& agreed, Close& last);
	bool Talk(Agreement& agreed, Close& last);
	bool SettleNow(HostOffer now, uint32_t session, Agreement& agreed);
	void TryFullColour();
	void Look();
	void LookAtColour(uint64_t now_us, const HostPictures::Figures& f);
	void Said(const AppFigures& figures);
	bool WantsOther(std::span<const uint8_t> message);
	bool MayStay();
	void Tell(HostNews what) const {
		if (settings.tell != nullptr) {
			settings.tell(settings.tell_context, what);
		}
	}
};

// ---- Who is paired: the service's list while there is one, else that of the pairing

bool HostSession::Inside::IsKnown(const PublicKey& device) {
	if (settings.service != nullptr && settings.service->Now() != TitleAtService::State::Alone) {
		return !settings.service->IsDropped(device);
	}
	const std::lock_guard lock(pairing_mutex);
	return settings.pairing != nullptr ? settings.pairing->IsKnown(device) : settings.service != nullptr; // (a service that is gone, and the list is just being read)
}

void HostSession::Inside::Came(const PublicKey* device) {
	if (settings.service != nullptr) {
		settings.service->Sees(true, device);
	}
	if (const std::lock_guard lock(pairing_mutex); device != nullptr) {
		present = *device;
		if (settings.pairing != nullptr) {
			settings.pairing->Came(*device);
		}
	}
}

void HostSession::Inside::Went(const PublicKey* device, bool was_there) {
	if (settings.service != nullptr && was_there) {
		settings.service->Sees(false, nullptr);
	}
	if (const std::lock_guard lock(pairing_mutex); device != nullptr) {
		present.reset();
		if (settings.pairing != nullptr) {
			settings.pairing->Went(*device);
		}
	}
}

void HostSession::Inside::Left(const PublicKey& device) {
	if (settings.service != nullptr && settings.service->Now() != TitleAtService::State::Alone) {
		settings.service->Left(device);
		return;
	}
	const std::lock_guard lock(pairing_mutex);
	if (settings.pairing != nullptr) {
		settings.pairing->Left(device);
	}
}

void HostSession::Inside::Change(HostPairing* pairing) {
	const std::lock_guard lock(pairing_mutex);
	if (settings.pairing == pairing) {
		return;
	}
	if (settings.pairing != nullptr) {
		if (present) {
			settings.pairing->Went(*present);
		}
		settings.pairing->Save();
	}
	settings.pairing = pairing;
	if (pairing != nullptr && present) {
		pairing->Came(*present);
	}
}

// ---- The door's thread

void HostSession::Inside::Wait() {
	const uint64_t        each = IsSet(settings.doors[0]) && IsSet(settings.doors[1]) ? DOOR_US / 2 : DOOR_US;
	const bool            any  = IsSet(settings.doors[0]) || IsSet(settings.doors[1]);
	Sleeper               sleeper;
	std::unique_ptr<Line> caller; // the next one
	while (!over && !turns) {
		if (settings.service != nullptr) {
			HandOver::Caller handed;
			caller.reset(caller != nullptr ? caller.release() : new (std::nothrow) Line);
			if (caller == nullptr) {
				sleeper.Until(NowUs() + each);
				continue;
			}
			if (settings.service->Next(any ? 0 : NowUs() + DOOR_US, caller->Way(), handed)) {
				LetIn(std::move(caller), handed.from, std::span<const uint8_t>(handed.greeting).first(handed.size));
				continue;
			}
		}
		for (size_t i = 0; i < doors.size() && !over && !turns; i++) {
			if (!IsSet(settings.doors[i])) {
				continue;
			}
			if (settings.pairing != nullptr) {
				settings.pairing->Step(NowUs());
			}
			if (caller == nullptr) {
				caller.reset(new (std::nothrow) Line);
			}
			if (caller == nullptr) {
				sleeper.Until(NowUs() + each);
				continue;
			}
			Address    from;
			Error      error;
			const auto got = doors[i].Next(NowUs() + each, caller->Way(), from, error);
			{
				const std::lock_guard lock(mutex);
				status.refused = static_cast<uint32_t>(doors[0].SentAway() + doors[1].SentAway());
			}
			if (got == KytyLink::Door::Got::App) {
				LetIn(std::move(caller), from);
			} else if (got == KytyLink::Door::Got::Asks) {
				settings.pairing->Take(doors[i].TakeAsker(), NowUs());
			} else if (got == KytyLink::Door::Got::Nothing && error.Any()) { // too many files open, for instance: that does not get better by asking at once
				sleeper.Until(NowUs() + each);
			}
		}
	}
	if (settings.pairing != nullptr) {
		settings.pairing->Close();
	}
}

// `greeting`: what it has said to the service already.
void HostSession::Inside::LetIn(std::unique_ptr<Line> caller, const Address& from, std::span<const uint8_t> greeting) {
	const Address            at    = caller->Way().Local();
	const uint64_t           until = NowUs() + GREETING_US;
	std::span<const uint8_t> message;
	AppCan                   can;
	if (const auto* device = caller->Way().Device(); device != nullptr && !IsKnown(*device)) {
		return; // taken off the list in this moment: hung up on, as the door does it from now on
	}
	caller->Begin();
	const auto got = greeting.empty() ? caller->Hear(until, message) : Line::Got::Message;
	message        = greeting.empty() ? message : greeting;
	if (got == Line::Got::Closed && caller->Word().reason == CloseReason::Unpaired) { // it has come only to say this, also when another one is connected
		if (const auto* device = caller->Way().Device(); device != nullptr) {
			Left(*device);
		}
		caller->Finish({});
		return;
	}
	if (got != Line::Got::Message || !ReadAppGreeting(message, settings.players, can)) {
		caller->Finish(Closing(CloseReason::Broken, "No greeting"));
		return;
	}
	if (there && !leaving) {
		if (can.instance == AppInstance {} || can.instance != app.instance) {
			{
				const std::lock_guard lock(mutex);
				status.sent_away++;
			}
			caller->Finish(Closing(CloseReason::Busy));
			return;
		}
		replaced = true; // the same app lost its connection, and is back before we noticed
	}
	line_thread.Join();
	replaced    = false;
	leaving     = false;
	line        = std::move(caller);
	app         = can;
	app_address = from;
	local       = at;
	there       = line_thread.Start<&Inside::Connection>(*this, "link line");
	if (!there) {
		line->Finish(Closing(CloseReason::NoRoom));
		line.reset();
	}
}

// ---- The connection's thread

// As Settle, and in full colour only when the network is known to carry it.
bool HostSession::Inside::SettleNow(HostOffer now, uint32_t session, Agreement& agreed) {
	HalfColour half = HalfColour::No;
	if (!Settle(now, app, session, agreed, &half)) {
		return false;
	}
	const std::lock_guard lock(mutex);
	may_be_full = IsFullColour(agreed.codec);
	if (may_be_full) {
		full_colour.Asks(uint64_t {agreed.picture_bytes} * agreed.rate / 125000);
		if (!full_colour.May()) {
			half            = full_colour.TooSlow() ? HalfColour::Network : HalfColour::Trying;
			now.full_colour = false;
		}
	}
	Settle(now, app, session, agreed, nullptr, pace); // (the colour was chosen by the agreed rate alone)
	status.half_colour = half;
	return true;
}

void HostSession::Inside::TryFullColour() {
	bool tries = false;
	{
		const std::lock_guard lock(mutex);
		tries = may_be_full && !full_colour.Rests();
	}
	pictures.TryFullColour(tries);
}

// False: nothing comes of it, and `last` says why.
bool HostSession::Inside::Agree(Agreement& agreed, Close& last) {
	std::array<uint8_t, MAX_CONTROL> out;
	std::span<const uint8_t>         message;
	Error                            error;
	HostOffer                        now;
	{
		const std::lock_guard lock(mutex);
		now       = offer;
		offered   = false;
		send_away = false;
		pace      = 0;
		full_colour.Begin();
	}
	SessionKeys keys = line->TakeKeys();
	if (!SettleNow(now, keys.Session(), agreed)) {
		last = Closing(CloseReason::NoneShared, "No picture");
		return false;
	}
	media.reset(new (std::nothrow) MediaEnd);
	if (media == nullptr) {
		last = Closing(CloseReason::NoRoom);
		return false;
	}
	if (!media->Open(local, settings.datagram_port, error, settings.marked)) {
		last = Closing(CloseReason::Other, "No port");
		return false;
	}
	const auto say = [&](size_t size) { return line->Say(std::span<const uint8_t>(out).first(size)); };
	last = Closing(CloseReason::Broken, "No UDP"); // unless it ends otherwise
	if (!say(WriteHostGreeting(settings.name, settings.players, out)) || !say(WriteAgreement(agreed, out)) || !say(WriteWay(local, media->Port(), agreed.session, out))) {
		return false;
	}
	Address to = app_address;
	for (const uint64_t until = NowUs() + MEETING_US; !over && !replaced;) {
		const auto got = line->Hear(std::min(until, NowUs() + LISTEN_US), message);
		if (got == Line::Got::Message && ReadWay(message, agreed.session, to.port)) {
			if (media->Begin(std::move(keys), to, error)) {
				return true;
			}
			break;
		}
		if (got == Line::Got::Closed) {
			last = line->Word();
			break;
		}
		if ((got == Line::Got::Nothing && NowUs() >= until) || got == Line::Got::Lost) {
			break;
		}
	}
	if (over) {
		const std::lock_guard lock(mutex);
		last = why;
	}
	return false;
}

// The app greets once more: what its screen can show has changed, or what its player wants. True: it is another thing than before.
bool HostSession::Inside::WantsOther(std::span<const uint8_t> message) {
	AppCan now;
	if (!IsGreeting(message) || !ReadAppGreeting(message, settings.players, now) || !now.sdr) { // (one without SDR would end with no picture at all)
		return false;
	}
	now.rate         = now.rate != 0 ? now.rate : app.rate; // (once said, it stays)
	const bool other = now.hdr != app.hdr || now.full_colour != app.full_colour || now.rate != app.rate || now.ceiling_kbit != app.ceiling_kbit || now.look != app.look || now.light != app.light || now.player != app.player || now.fine != app.fine || now.due_times != app.due_times || now.choice != app.choice || now.sound_channels != app.sound_channels || now.room != app.room;
	const bool chosen = app.chooses_tv && now.tv != TvShows::NotSaid;
	if (chosen) {
		const std::lock_guard lock(mutex);
		tv_wish = now.tv;
		said_tv = TvShows::NotSaid; // (he gets an answer, also when it is what he was told last)
	}
	if (now.full_colour != app.full_colour || now.ceiling_kbit != app.ceiling_kbit) {
		const std::lock_guard lock(mutex);
		full_colour.Begin();
	}
	app.hdr          = now.hdr;
	app.full_colour  = now.full_colour;
	app.rate         = now.rate;
	app.ceiling_kbit = now.ceiling_kbit;
	app.look         = now.look;
	app.light        = now.light;
	app.player       = now.player;
	app.fine         = now.fine;
	app.due_times    = now.due_times;
	app.choice       = now.choice;
	app.sound_channels = now.sound_channels;
	app.room         = now.room;
	return other || chosen;
}

// It may be taken off the list at any time.
bool HostSession::Inside::MayStay() {
	const PublicKey* const device = line->Way().Device();
	return device == nullptr || IsKnown(*device);
}

// Until one of the two ends it. False: without a word, so that there is nobody to say goodbye to.
bool HostSession::Inside::Talk(Agreement& agreed, Close& last) {
	std::array<uint8_t, MAX_CONTROL> out;
	bool                             more = false;
	std::optional<uint8_t>           said_place;
	bool                             covered = false; // as the app says it
	while (!replaced) {
		std::span<const uint8_t> message;
		const auto               got = line->Hear(more ? 0 : NowUs() + LISTEN_US, message);
		if (got == Line::Got::Lost) {
			return false;
		}
		if (got == Line::Got::Closed) {
			last = line->Word();
			return true;
		}
		if (AppFigures says; got == Line::Got::Message && ReadAppFigures(message, says)) {
			Said(says);
		} else if (bool is = false; got == Line::Got::Message && ReadCovered(message, is)) {
			covered = is;
		} else if (got == Line::Got::Message && pads.Message(message)) { // one that nobody knows is from a later build
			Tell(HostNews::Input);
		}
		const uint64_t now = NowUs();
		if (const uint64_t theirs = line->TheirClock(now); theirs != 0) {
			pads.ClocksAre(static_cast<int64_t>(now - theirs));
		}
		const bool wants_other = got == Line::Got::Message && WantsOther(message);
		HostOffer  another;
		{
			const std::lock_guard lock(mutex);
			if (over || send_away) {
				last = why;
				return true;
			}
			another = std::exchange(offered, false) || wants_other ? offer : HostOffer {.width = 0};
			status.app.hdr          = app.hdr;
			status.app.full_colour  = app.full_colour;
			status.app.rate         = app.rate;
			status.app.ceiling_kbit = app.ceiling_kbit;
			status.app.look         = app.look;
			status.app.light        = app.light;
			status.app.player       = app.player;
			status.app.fine         = app.fine;
			status.app.due_times    = app.due_times;
			status.app.choice       = app.choice;
			status.app.sound_channels = app.sound_channels;
			status.app.room         = app.room;
		}
		if (wants_other) {
			sound.Takes(app.sound_channels);
			pictures.Change(app.look, app.fine, app.due_times);
		}
		Agreement next;
		if (SettleNow(another, agreed.session, next)) {
			next.sound      = agreed.sound;
			const bool says = next != agreed && line->Say(std::span<const uint8_t>(out).first(WriteAgreement(next, out)));
			if (says) {
				agreed = next;
				const std::lock_guard lock(mutex);
				status.agreed = agreed;
			}
			if (says || wants_other) { // (another ceiling may give the same agreement)
				pictures.Change(agreed, CeilingBytes(app));
			}
			TryFullColour();
		}
		if (wants_other) { // (after all of it is in force)
			Tell(HostNews::App);
		}
		if (pictures.Hopeless(NowUs())) {
			last = Closing(CloseReason::NoRoom);
			return true;
		}
		if (settings.service != nullptr && settings.service->Now() == TitleAtService::State::Off) {
			last = Closing(CloseReason::Left, "Switched off");
			return true;
		}
		if (!MayStay()) {
			last = Closing(CloseReason::Unpaired);
			return true;
		}
		std::optional<NetworkFigures> network;
		std::optional<uint8_t>        is;
		TvShows                       shows     = TvShows::NotSaid;
		bool                          lies_anew = false; // or no longer
		{
			const std::lock_guard lock(mutex);
			network         = std::exchange(tells, std::nullopt);
			is              = place;
			shows           = tv;
			const bool lies = covered && Plays(is, app.player);
			lies_anew       = lies != std::exchange(status.covered, lies);
		}
		if (lies_anew) {
			Tell(HostNews::Covered);
		}
		if (is && is != said_place && line->Say(std::span<const uint8_t>(out).first(WritePlace(*is, out)))) {
			said_place = is;
		}
		if (app.chooses_tv && shows != TvShows::NotSaid && shows != said_tv && line->Say(std::span<const uint8_t>(out).first(WriteTvPicture(shows, out)))) {
			said_tv = shows;
		}
		if (network) {
			line->Say(std::span<const uint8_t>(out).first(WriteNetworkFigures(*network, out)));
		}
		pads.Send(NowUs(), *line);
		more = overlay.Send(*line);
	}
	return false;
}

void HostSession::Inside::Said(const AppFigures& says) {
	const std::lock_guard lock(mutex);
	status.app_says = says;
	said_at         = NowUs();
	status.in_all.lost += says.lost;
	status.in_all.late += says.late;
	status.in_all.spare += says.spare;
}

void HostSession::Inside::Connection() {
	Agreement                agreed;
	Close                    last;
	bool                     goodbye = true;
	std::optional<PublicKey> device; // that came in by its key
	if (line->Way().Device() != nullptr) {
		device = *line->Way().Device();
	}
	if (Agree(agreed, last)) {
		const uint32_t number = ++connections;
		{
			const std::lock_guard lock(mutex);
			tells.reset(); // of the connection before
			place.reset();
			tv = tv_wish = said_tv = TvShows::NotSaid;
			status.app    = app;
			status.device = device;
			status.agreed = agreed;
		}
		overlay.Begin();
		pads.Begin(*media, app.recentres);
		sound.Begin(*media, agreed.sound, app.sound_channels);
		pictures.Begin(number, *media, agreed, CeilingBytes(app), app.look, app.fine, app.due_times);
		TryFullColour();
		media_over = false;
		last       = {}; // lost, unless it ends otherwise
		if (media_thread.Start<&Inside::Datagrams>(*this, "link media")) {
			Came(device ? &*device : nullptr);
			{
				const std::lock_guard lock(mutex);
				status.connection = number;
			}
			Tell(HostNews::App);
			goodbye = Talk(agreed, last);
		} else {
			last = Closing(CloseReason::NoRoom);
		}
		{
			const std::lock_guard lock(mutex);
			leaving = true; // first: who sees that nobody is there may knock at once
			status  = {.last = last, .sent_away = status.sent_away, .refused = status.refused};
		}
		Went(device ? &*device : nullptr, true);
		Tell(HostNews::App);
		// First those who use the datagrams, then their thread, then the port.
		pictures.End();
		sound.End();
		pads.End();
		overlay.End();
		media_over = true;
		media_thread.Join();
	} else {
		Went(device ? &*device : nullptr, false);
	}
	{
		const std::lock_guard lock(mutex);
		status.last = last;
	}
	leaving = true;
	if (goodbye && !replaced) {
		line->Finish(last);
	}
	if (device && line->Word().reason == CloseReason::Unpaired) {
		Left(*device);
	}
	media.reset();
	line.reset();
	there = false;
}

// ---- The datagrams' thread

void HostSession::Inside::LookAtColour(uint64_t now_us, const HostPictures::Figures& f) {
	{
		const std::lock_guard lock(mutex);
		if (!may_be_full) {
			return;
		}
		const bool ran = full_colour.May(), slow = full_colour.TooSlow();
		full_colour.Look(now_us, {.pictures = f.begun,
		                          .left_out = f.NetworkLeftOut(),
		                          .share    = f.NetworksShare(),
		                          .tried    = f.tried.pictures,
		                          .waited   = f.tried.waited});
		offered = offered || full_colour.May() != ran || full_colour.TooSlow() != slow; // the connection's thread settles it anew
	}
	TryFullColour();
}

void HostSession::Inside::Look() {
	const auto            f     = pictures.TakeFigures();
	const auto            input = pads.TakeInput();
	const uint64_t        now   = NowUs();
	LookAtColour(now, f);
	const std::lock_guard lock(mutex);
	if (status.connection == 0) { // it is going
		return;
	}
	status.pictures  = f.begun;
	status.left_out  = f.left_out;
	status.not_whole = f.not_whole;
	status.kbit      = static_cast<uint32_t>(f.bytes * 8 * 1000 / SECOND_US);
	status.trip_us   = line->TripUs();
	status.rate      = f.rate;
	status.why       = f.why;
	status.spare     = f.spare;
	status.crowded   = f.crowded;
	status.quality   = f.quality;
	status.tried     = f.tried;
	status.encode    = f.encode;
	status.network   = f.network;
	status.in_all.left_out += f.left_out;
	status.in_all.spare += f.spare;
	status.in_all.crowded += f.crowded;
	if (f.begun + f.left_out != 0) {
		tells = f.ForTheApp(status.agreed.codec);
		const uint32_t next = NextPace(pace, (f.begun + f.left_out + f.crowded) * 1000);
		offered             = offered || next != pace; // the connection's thread settles it anew
		pace                = next;
	}
	if (input) {
		status.input = input;
		input_at     = now;
	} else if (now > input_at + INPUT_US) {
		status.input.reset();
	}
	if (now > said_at + SAID_US) {
		status.app_says.reset();
	}
}

void HostSession::Inside::Datagrams() {
	Sleeper  sleeper;
	uint64_t look_at = NowUs() + SECOND_US;
	while (!media_over) {
		const bool     something = media->Wait(sleeper, std::min(pictures.NextDue(NowUs()), pads.NextDue()));
		const uint64_t now       = NowUs();
		bool           input     = false;
		if (something && media->Receive(now, [&](const Opened& opened) {
			    if (opened.header.channel == Channel::Picture) {
				    pictures.Receive(now, opened);
			    } else {
				    pads.Receive(now, opened);
				    input = true;
			    }
		    })) {
			line->Heard(now);
		}
		if (input) {
			Tell(HostNews::Input);
		}
		pads.Repeat(now);
		while (pictures.Fill(now, *media)) {
			media->Flush(now);
		}
		media->Flush(now);
		if (const uint64_t sent = NowUs(); sent > now + HELD_US) { // the system took the processor away, or another thread had the pictures
			pictures.Left(sent);
		}
		if (now >= look_at) {
			look_at += SECOND_US;
			Look();
		}
	}
}

// ---- The emulator's calls

HostSession::HostSession(): m_inside(std::make_unique<Inside>()) {}

HostSession::~HostSession() {
	End();
}

bool HostSession::Inside::OpenDoors(Error& error) {
	Admits admits = settings.pairing != nullptr ? settings.pairing->Admitted() : Admits {};
	admits.secret = &settings.secret;
	for (size_t i = 0; i < doors.size(); i++) {
		if (IsSet(settings.doors[i]) && !doors[i].Open(settings.doors[i], admits, answered, error)) {
			doors[0].Close();
			return false;
		}
	}
	return true;
}

bool HostSession::Begin(const HostSettings& settings, const HostOffer& offer, Error& error) {
	End();
	auto& in = *m_inside;
	if (!settings.secret.Is() && settings.pairing == nullptr && settings.service == nullptr) {
		error.Set("there is no secret and no list of devices: nobody could be let in");
		return false;
	}
	if (!IsSet(settings.doors[0]) && !IsSet(settings.doors[1]) && settings.service == nullptr) {
		error.Set("there is no address to listen at");
		return false;
	}
	in.settings = settings;
	if (!in.OpenDoors(error)) {
		in.settings.secret = {};
		return false;
	}
	in.offer  = offer;
	in.status = {};
	in.over   = false;
	if (!in.door_thread.Start<&Inside::Wait>(in, "link door")) {
		error.Set("the system has no thread for it");
		for (auto& door: in.doors) {
			door.Close();
		}
		in.settings.secret = {};
		return false;
	}
	return true;
}

bool HostSession::Listen(const std::array<Address, 2>& doors, HostPairing* pairing, Error& error) {
	auto& in = *m_inside;
	if (!in.door_thread.IsThere()) {
		error.Set("the session has not begun");
		return false;
	}
	in.turns = true;
	in.door_thread.Join();
	in.turns = false;
	for (auto& door: in.doors) {
		door.Close();
	}
	in.Change(pairing);
	in.settings.doors = doors;
	const bool open   = in.OpenDoors(error);
	if (!open) {
		in.settings.doors = {};
	}
	if (!in.door_thread.Start<&Inside::Wait>(in, "link door")) {
		error.Set("the system has no thread for it");
		for (auto& door: in.doors) {
			door.Close();
		}
		return false;
	}
	return open;
}

void HostSession::End(const Close& why) {
	if (!m_inside->door_thread.IsThere() && !m_inside->line_thread.IsThere()) {
		return;
	}
	{
		const std::lock_guard lock(m_inside->mutex);
		m_inside->why = why;
	}
	m_inside->over = true;
	m_inside->door_thread.Join();
	m_inside->line_thread.Join();
	if (m_inside->settings.pairing != nullptr) {
		m_inside->settings.pairing->Save();
	}
	for (auto& door: m_inside->doors) {
		door.Close();
	}
	m_inside->settings.secret = {};
}

Address HostSession::Door(size_t i) const {
	return i < m_inside->doors.size() ? m_inside->doors[i].Local() : Address {};
}

HostStatus HostSession::Status() {
	const std::lock_guard lock(m_inside->mutex);
	return m_inside->status;
}

void HostSession::Offer(const HostOffer& offer) {
	const std::lock_guard lock(m_inside->mutex);
	m_inside->offered = m_inside->offered || offer != m_inside->offer;
	m_inside->offer   = offer;
}

void HostSession::SendAway(const Close& why) {
	const std::lock_guard lock(m_inside->mutex);
	m_inside->why       = why;
	m_inside->send_away = m_inside->status.connection != 0;
}

PictureWanted HostSession::NextPicture(uint64_t now_us, bool again) {
	return m_inside->pictures.Next(now_us, again);
}

PictureSent HostSession::SendPicture(uint64_t now_us, const PictureWanted& wanted, const PictureFacts& facts, std::span<const uint16_t> tables,
                                     const CoderOutput& coded, Replaced* replaced) {
	return m_inside->pictures.Send(now_us, wanted, facts, tables, coded, replaced);
}

uint8_t HostSession::SoundChannels() const {
	return m_inside->sound.Channels();
}

void HostSession::SendSound(std::span<const uint8_t> samples, uint8_t channels) {
	m_inside->sound.Send(samples, channels);
}

OverlayTaken HostSession::SetOverlay(const OverlayPicture& picture) {
	return m_inside->overlay.Set(picture);
}

void HostSession::AppIs(uint8_t player) {
	const std::lock_guard lock(m_inside->mutex);
	m_inside->place = player;
}

void HostSession::TvIs(TvShows shows) {
	const std::lock_guard lock(m_inside->mutex);
	m_inside->tv = shows;
}

std::optional<TvShows> HostSession::TakeTvWish() {
	const std::lock_guard lock(m_inside->mutex);
	const auto            wish = std::exchange(m_inside->tv_wish, TvShows::NotSaid);
	return wish == TvShows::NotSaid ? std::nullopt : std::optional(wish);
}

HostPads& HostSession::Pads() {
	return m_inside->pads;
}

} // namespace KytyLink
