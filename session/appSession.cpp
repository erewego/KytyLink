#include "session/appSession.h"

#include "transport/sleeper.h"
#include "transport/tcpSocket.h"

#include <algorithm>
#include <chrono>
#include <new>
#include <optional>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint64_t FIRST_US       = 4000000;  // to find a host
constexpr uint64_t AGAIN_US       = 30000000; // to come back to one
constexpr uint64_t STEADY_US      = 5000000;  // a connection that held for less does not begin that anew: else a host that always fails is tried for ever
constexpr uint64_t LEAST_PAUSE_US = 100000;   // between two tries
constexpr uint64_t MOST_PAUSE_US  = 2000000;
constexpr uint64_t ANSWER_US      = 1000000;  // of one try, for the host to answer at all: a new try asks anew, and the player may change his mind
constexpr uint64_t HELLO_US       = 2000000;  // and to show that it knows the secret
constexpr uint64_t MEETING_US     = 5000000;  // and to say what will come
constexpr uint64_t LISTEN_US      = 10000;    // so late the connection's thread sees what else there is to do
constexpr uint64_t NO_MEDIA_US    = 5000000;  // the two ends send datagrams twice a second at least: without any for so long there is no way for them
constexpr uint64_t LEAVE_US       = 1000;     // so late goes out what the pads left
constexpr uint32_t GATHER_US      = 200;
constexpr uint64_t SECOND_US      = 1000000;

std::array<char, 64> NameOf(const char* text) {
	std::array<char, 64> name = {};
	SetText(name, text);
	return name;
}

} // namespace

AppSession::AppSession(const char* name): m_name(NameOf(name)), m_instance(NewInstance()) {}

AppSession::~AppSession() {
	Disconnect();
	m_line_thread.Join();
}

template <typename Change>
void AppSession::Tell(uint32_t number, Change change) {
	const std::lock_guard lock(m_mutex);
	if (m_number == number) {
		change(m_status);
	}
}

void AppSession::Note(const Error& error) {
	if (error.Any()) {
		const std::lock_guard lock(m_mutex);
		m_error = error;
	}
}

// ---- The window's thread

void AppSession::Connect(const Address& to, const Introduction& by, const PlayerCan& can, bool again) {
	bool start = false;
	{
		const std::lock_guard lock(m_mutex);
		m_target = {.number = ++m_number, .to = to, .by = by, .can = can, .again = again};
		m_wish   = can;
		m_wanted = true;
		m_status = {.link = LinkStep::Connecting};
		m_error.Clear();
		start = !std::exchange(m_running, true);
	}
	m_changed.notify_all();
	if (start && !m_line_thread.Start<&AppSession::Run>(*this, "link line")) { // the one before has left Run already
		const std::lock_guard lock(m_mutex);
		m_running = false;
		m_wanted  = false;
		m_status  = {.problem = Problem::NoMemory};
	}
}

void AppSession::Wish(const PlayerCan& can) {
	const std::lock_guard lock(m_mutex);
	const TvShows         tv = can.tv != TvShows::NotSaid ? can.tv : m_wish.tv; // (a choice that is not told yet stays one)
	m_wish                   = can;
	m_wish.tv                = tv;
}

void AppSession::TakeWish(AppCan& can) {
	const std::lock_guard lock(m_mutex);
	can.hdr          = m_wish.hdr;
	can.full_colour  = m_wish.full_colour;
	can.rate         = CheckedPictureRate(m_wish.rate);
	can.ceiling_kbit = CheckedCeiling(m_wish.ceiling_kbit);
	can.look         = Checked(m_wish.look);
	can.player       = m_wish.player;
	can.fine         = m_wish.fine;
	can.due_times    = m_wish.due_times;
	can.choice       = m_wish.choice;
	can.tv           = std::exchange(m_wish.tv, TvShows::NotSaid);
	can.tv           = m_head ? can.tv : TvShows::NotSaid;
	can.room         = m_head ? CheckedRoom(m_wish.room) : RoomSize {};
	can.sound_channels = CheckedSoundChannels(m_wish.sound_channels);
	can.light        = m_wish.hdr && m_wish.light && IsRight(*m_wish.light) ? m_wish.light : std::nullopt;
}

void AppSession::Disconnect() {
	{
		const std::lock_guard lock(m_mutex);
		m_number++;
		m_wanted = false;
		m_target = {};
		m_status = {};
	}
	m_changed.notify_all();
}

SessionStatus AppSession::Status() {
	const std::lock_guard lock(m_mutex);
	SessionStatus         status = m_status;
	if (status.link != LinkStep::None) {
		status.picture    = status.picture || (status.connection != 0 && m_feed.HasPicture());
		m_status.picture  = status.picture;
		status.wants_pads = status.connection != 0 && m_feed.WantsPads();
	}
	return status;
}

void AppSession::HasHeadset(bool eyes) {
	const std::lock_guard lock(m_mutex);
	m_head = true;
	m_eyes = eyes;
}

void AppSession::HasNoHeadset() {
	const std::lock_guard lock(m_mutex);
	m_head = m_eyes = false;
}

void AppSession::Headset(const HeadsetState& state) {
	m_feed.HeadsetAsked(state.number, state.worn, NowUs());
	m_pads.Headset(state);
}

Error AppSession::LastError() {
	const std::lock_guard lock(m_mutex);
	return m_error;
}

AppSession::Sent AppSession::TakeSent() {
	const std::lock_guard lock(m_mutex);
	return std::exchange(m_sent, {});
}

// ---- The connection's thread

void AppSession::Run() {
	for (;;) {
		Target target;
		{
			const std::lock_guard lock(m_mutex);
			if (!std::exchange(m_wanted, false)) {
				m_running = false;
				return;
			}
			target = m_target;
		}
		Pursue(target);
		m_line.reset();
	}
}

void AppSession::Pursue(const Target& target) {
	bool     ever    = false; // it was connected
	uint64_t until   = NowUs() + (target.again ? AGAIN_US : FIRST_US);
	uint64_t pause   = LEAST_PAUSE_US;
	uint32_t hung_up = 0; // in a row: by whom it was not let in
	while (Is(target)) {
		const Outcome o = Try(target);
		hung_up         = o.problem == Problem::OtherKey ? hung_up + 1 : 0;
		if (o.ran && (!ever || o.ran_us >= STEADY_US)) {
			ever  = true;
			until = NowUs() + AGAIN_US;
			pause = LEAST_PAUSE_US;
		}
		// Once can also be a network that broke the connection just then.
		const bool final = (o.final && !(ever && o.unless)) || (!ever && hung_up == 2);
		if (final || NowUs() >= until) {
			Tell(target.number, [&](SessionStatus& s) {
				s = {.problem = final || !ever ? o.problem : Problem::Lost};
				SetText(s.note, o.note);
			});
			return;
		}
		Tell(target.number, [&](SessionStatus& s) {
			s = {.link = LinkStep::Connecting, .picture = s.picture, .player = s.player};
			s.figures.quality = ever ? Quality::Lost : Quality::Good;
		});
		std::unique_lock lock(m_mutex);
		m_changed.wait_for(lock, std::chrono::microseconds(pause), [&] { return !Is(target); });
		pause = std::min(pause * 2, MOST_PAUSE_US);
	}
}

AppSession::Outcome AppSession::Said(const Close& word) {
	Error error;
	error.Set(word.text[0] != '\0' ? word.text.data() : "the host ended it");
	Note(error);
	const char* note = m_line->Word().text.data(); // the line stays until the outcome was told
	switch (word.reason) {
		case CloseReason::Left:
		case CloseReason::TitleEnded: return {.final = true, .problem = Problem::Ended, .note = note};
		case CloseReason::NoRoom: return {.final = true, .problem = Problem::NoMemory, .note = note};
		case CloseReason::Broken: return {.problem = Problem::NotStarted, .note = note}; // what one of the two lost on the way may come the next time
		case CloseReason::Busy: return {.final = true, .problem = Problem::Busy, .note = note};
		case CloseReason::Unpaired: return {.final = true, .problem = Problem::Unpaired};
		case CloseReason::NoneShared:
		case CloseReason::Other: break;
	}
	return {.final = true, .problem = Problem::NotStarted, .note = note};
}

AppSession::Outcome AppSession::Try(const Target& target) {
	TcpSocket connection;
	Error     error;
	if (!target.by.Is()) {
		return {.final = true, .problem = Problem::OtherKey};
	}
	if (!connection.Connect(target.to, NowUs() + ANSWER_US, error)) {
		Note(error);
		return {.problem = connection.WasCut() ? Problem::Busy : Problem::NotFound};
	}
	const Address  local = connection.Local();
	const uint64_t until = NowUs() + HELLO_US;
	m_line.reset(new (std::nothrow) Line);
	m_media.reset(new (std::nothrow) MediaEnd);
	if (m_line == nullptr || m_media == nullptr) {
		return {.final = true, .problem = Problem::NoMemory};
	}
	if (!m_line->Begin(std::move(connection), target.by, until, error)) {
		Note(error);
		// One who does not take our word for it hangs up at once; so does one that is just ending. One who has too many callers cuts the connection.
		return {.problem = m_line->WasCut() ? Problem::Busy : NowUs() < until ? Problem::OtherKey : Problem::NotFound};
	}
	Agreement agreed;
	Outcome   o = Meet(target, local, agreed);
	if (o.ran) {
		const uint64_t began = NowUs();
		o                    = Talk(target, agreed);
		o.ran                = m_heard_at != 0;
		o.ran_us             = NowUs() - began;
	} else {
		m_feed.Forget();
	}
	m_media.reset();
	return o;
}

// Until both have said all that has to be said. `ran`: now it is a connection.
AppSession::Outcome AppSession::Meet(const Target& target, const Address& local, Agreement& agreed) {
	std::array<uint8_t, MAX_CONTROL> out;
	Error                            error;
	AppCan                           can;
	can.name     = m_name;
	can.instance = m_instance;
	can.width    = target.can.width;
	can.height   = target.can.height;
	can.eyes_width  = target.can.eyes_width;
	can.eyes_height = target.can.eyes_height;
	can.pieces   = m_feed.Prepare(target.can.most_packets);
	can.pyrowave = true;
	can.sdr      = true;
	{
		const std::lock_guard lock(m_mutex);
		m_wish.tv = TvShows::NotSaid; // the setting is the host's: nobody has chosen before it has said it
	}
	TakeWish(can);
	can.two_eyes = target.can.two_eyes;
	can.sound    = target.can.sound;
	can.pads     = MAX_PADS;
	{
		const std::lock_guard lock(m_mutex);
		can.head      = m_head;
		can.recentres = m_head;
		can.apart     = m_head;
		can.chooses_tv = m_head;
		can.eyes = m_eyes;
	}
	const auto say = [&](size_t size) { return m_line->Say(std::span<const uint8_t>(out).first(size)); };
	if (can.pieces == 0) {
		m_line->Finish(Closing(CloseReason::NoRoom));
		return {.final = true, .problem = Problem::NoMemory};
	}
	m_said = can;
	m_host = {}; // until it says more
	say(WriteAppGreeting(can, out));
	const uint64_t until = NowUs() + MEETING_US;
	bool           heard = false; // the host said something: we are past its door
	for (;;) {
		std::span<const uint8_t> message;
		const auto               got = m_line->Hear(std::min(until, NowUs() + LISTEN_US), message);
		if (!Is(target)) {
			m_line->Finish(Closing(CloseReason::Left));
			return {};
		}
		if (got == Line::Got::Closed) {
			m_line->Finish({});
			return Said(m_line->Word());
		}
		if (got == Line::Got::Lost || (got == Line::Got::Nothing && NowUs() >= until)) {
			Note(m_line->Why());
			return {.problem = m_line->WasCut() && !heard ? Problem::Busy : Problem::NotFound}; // the door may cut it just after we took it for open
		}
		heard = heard || got == Line::Got::Message;
		ControlHead head;
		if (got != Line::Got::Message || !ReadControlHead(message, head)) {
			continue;
		}
		if (IsGreeting(message)) {
			m_host = ReadHostPlayers(message);
			if (!m_host.Has(can.player)) {
				const Outcome o = HasNoPlayer(can.player);
				m_line->Finish(Closing(CloseReason::NoneShared, o.note));
				return o;
			}
		} else if (head.kind == static_cast<uint16_t>(ControlKind::Agreement)) {
			const bool right = ReadAgreement(message, agreed) && (agreed.codec == Codec::PyroWave1 || (can.full_colour && agreed.codec == Codec::PyroWave1Full)) &&
			                   (agreed.colour == Colour::Sdr709 || (can.hdr && agreed.colour == Colour::Hdr10)) && (!agreed.eyes || can.two_eyes) &&
			                   (!agreed.sound || (can.sound && agreed.sound->coding == SoundCoding::Pcm16));
			if (!right) {
				m_line->Finish(Closing(CloseReason::NoneShared, "Other version"));
				return {.final = true, .problem = Problem::NotStarted, .note = "Other version"};
			}
		} else if (head.kind == static_cast<uint16_t>(ControlKind::MediaWay)) {
			SessionKeys keys = m_line->TakeKeys();
			Address     to   = target.to;
			if (agreed.session == 0 || agreed.session != keys.Session() || !ReadWay(message, agreed.session, to.port)) {
				m_line->Finish(Closing(CloseReason::Broken, "No UDP"));
				return {.problem = Problem::NotStarted};
			}
			if (!m_media->Open(local, 0, error, m_marks) || !m_media->Begin(std::move(keys), to, error)) {
				Note(error);
				m_line->Finish(Closing(CloseReason::Other, "No port"));
				return {.final = true, .problem = Problem::NotStarted, .note = "No port"};
			}
			if (!say(WriteWay(local, m_media->Port(), agreed.session, out))) {
				Note(m_line->Why());
				return {.problem = Problem::NotFound};
			}
			m_feed.Begin(agreed, can.hdr, can.full_colour);
			m_pads.Begin(*m_media, ++m_connections);
			return {.ran = true};
		}
	}
}

// The host does not know what this device's player wants to be. An older one would make him player 1, or nobody: it is not asked.
AppSession::Outcome AppSession::HasNoPlayer(uint8_t player) {
	return {.final = true, .problem = Problem::NotStarted, .note = player == 0 ? "No watching" : "No player 2"};
}

AppSession::Outcome AppSession::Talk(const Target& target, Agreement& agreed) {
	m_now   = target.number;
	m_asked = target.can.width != 0 && target.can.height != 0 ? PictureSize {target.can.width, target.can.height} : PictureSize {agreed.width, agreed.height};
	const uint64_t began = NowUs();
	m_heard_at           = 0;
	{
		const std::lock_guard lock(m_mutex);
		m_says.reset(); // of the connection before
		m_network.reset();
	}
	m_media_over         = false;
	Outcome                o {.problem = Problem::Lost};
	std::optional<Close>   goodbye;
	std::optional<int64_t> trip;
	std::optional<uint8_t> place;                // that the host has said in this connection
	bool                   said_covered = false; // so the host takes it before it has heard anything
	if (!m_media_thread.Start<&AppSession::Datagrams>(*this, "link media")) {
		goodbye = Closing(CloseReason::NoRoom);
		o       = {.final = true, .problem = Problem::NoMemory};
	} else {
		Tell(target.number, [&](SessionStatus& s) {
			s = {.connection = m_connections, .link = LinkStep::Connected, .picture = s.picture, .agreed = agreed, .headset = m_said.head, .player = s.player};
			s.figures.asked = m_asked;
		});
	}
	while (!goodbye) {
		std::span<const uint8_t> message;
		const auto               got = m_line->Hear(NowUs() + LISTEN_US, message);
		const uint64_t           now = NowUs();
		if (!Is(target)) {
			goodbye = Closing(CloseReason::Left);
			break;
		}
		if (got == Line::Got::Lost) {
			Note(m_line->Why());
			break;
		}
		if (got == Line::Got::Closed) {
			o         = Said(m_line->Word());
			o.problem = o.problem == Problem::NotStarted ? Problem::Ended : o.problem;
			goodbye   = Close {};
			break;
		}
		if (Agreement another; got == Line::Got::Message && !m_pads.Message(now, message)) { // one that nobody knows is from a later build
			if (m_feed.ReceiveOverlay(message) == OverlayReceiver::Got::Broken) {
				goodbye = Closing(CloseReason::Broken, "Broken menu");
			} else if (NetworkFigures network; ReadNetworkFigures(message, network)) {
				const std::lock_guard lock(m_mutex);
				m_network = network;
			} else if (uint8_t player = 0; ReadPlace(message, player)) {
				place = player;
				Tell(target.number, [&](SessionStatus& s) { s.player = player; });
			} else if (TvShows shows = TvShows::NotSaid; ReadTvPicture(message, shows)) {
				Tell(target.number, [&](SessionStatus& s) { s.tv = shows; s.tv_said++; });
			} else if (ReadAgreement(message, another) && another.session == agreed.session) {
				agreed = another;
				Tell(target.number, [&](SessionStatus& s) { s.agreed = agreed; });
			}
		}
		if (m_feed.Broken()) {
			goodbye = Closing(CloseReason::Broken, "Broken picture");
		}
		if (const auto best = m_line->BestTrip(); best && best != trip) {
			trip = best;
			m_pads.BestTrip(*best);
		}
		if (const uint64_t theirs = m_line->TheirClock(now); theirs != 0) {
			m_feed.ClocksAre(static_cast<int64_t>(now - theirs), m_line->TripUs());
		}
		m_pads.Send(*m_line);
		std::optional<AppFigures> says;
		{
			const std::lock_guard lock(m_mutex);
			says = std::exchange(m_says, std::nullopt);
		}
		if (says) {
			std::array<uint8_t, 256> out;
			m_line->Say(std::span<const uint8_t>(out).first(WriteAppFigures(*says, out)));
		}
		AppCan can = m_said;
		TakeWish(can);
		if (!m_host.Has(can.player)) {
			o       = HasNoPlayer(can.player);
			goodbye = Closing(CloseReason::NoneShared, o.note);
			break;
		}
		if (can != m_said) { // said once more. A host that does not know this has none of it either
			std::array<uint8_t, MAX_CONTROL> out;
			m_said = can;
			m_feed.MayBe(can.hdr, can.full_colour);
			m_line->Say(std::span<const uint8_t>(out).first(WriteAppGreeting(m_said, out)));
			m_said.tv = TvShows::NotSaid; // once
		}
		if (const bool covered = m_covered && Plays(place, m_said.player); covered != said_covered) {
			std::array<uint8_t, 64> out;
			said_covered = covered;
			m_line->Say(std::span<const uint8_t>(out).first(WriteCovered(covered, out)));
		}
		if (const uint64_t heard = m_heard_at; now > std::max(heard, began) + NO_MEDIA_US) {
			Error error;
			error.Set("the connection works, but no datagram comes: does a firewall hold back UDP?");
			Note(error);
			goodbye = Closing(CloseReason::Broken, "No UDP");
			o       = heard != 0 ? o : Outcome {.final = true, .unless = true, .problem = Problem::NotStarted, .note = "Firewall?"};
		}
	}
	Tell(target.number, [&](SessionStatus& s) { s.connection = 0; });
	// First those who use the datagrams, then their thread.
	m_pads.End();
	m_feed.End();
	m_media_over = true;
	m_media_thread.Join();
	if (goodbye) {
		m_line->Finish(*goodbye);
	}
	return o;
}

// ---- The datagrams' thread

void AppSession::Look(uint64_t now_us) {
	const auto     t       = m_media->TakeTraffic();
	const auto     f       = m_feed.TakeFigures(now_us);
	const uint64_t all     = t.came + t.lost;
	const auto     lost    = static_cast<uint32_t>(all != 0 ? t.lost * 1000 / all : 0);
	const bool     nothing = now_us > m_heard_at + SECOND_US;
	std::optional<NetworkFigures> network;
	{
		const std::lock_guard lock(m_mutex);
		m_says  = f.says;
		network = std::exchange(m_network, std::nullopt);
		m_sent  = {m_sent.seconds + 1, m_sent.all + static_cast<uint32_t>(t.sent), std::max(m_sent.most, static_cast<uint32_t>(t.sent)), m_media->Marked()};
		m_coarse.Second(m_status.agreed, network ? &*network : nullptr);
	}
	// (While a title stands still a few datagrams come in a second, and a single one of them that is lost says nothing.)
	using Why = Weakness::Why;
	const auto why = [&]() -> Weakness {
		if (nothing) {
			return {Why::Silent};
		}
		if (lost > 20 && t.lost > 2) {
			return {Why::Lost, lost, 1000};
		}
		if (const Weakness holes = WithHoles(f.holes, f.says.damaged, f.says.shown); holes.why != Why::None) {
			return holes;
		}
		if (m_coarse.Is()) {
			return {Why::Coarse, m_coarse.Share(), 100};
		}
		if (network && network->left_out * 20 > network->pictures + network->left_out) {
			return {Why::LeftOut, network->left_out, network->pictures + network->left_out};
		}
		return {};
	}();
	Tell(m_now, [&](SessionStatus& s) {
		s.figures = {.quality           = why.why == Why::None ? Quality::Good : why.why == Why::Silent ? Quality::Lost : Quality::Weak,
		             .asked             = m_asked,
		             .shown             = {f.width, f.height},
		             .frames_per_second = f.says.shown,
		             .delay_ms          = f.says.total ? (f.says.total->middle_us + 500) / 1000 : 0,
		             .mbit_per_second   = static_cast<uint32_t>(t.came_bytes * 8 / SECOND_US),
		             .lost_per_mille    = lost,
		             .second            = s.figures.second + 1,
		             .weakness          = why,
		             .says_due          = f.says_due,
		             .even_fits         = f.even};
	});
}

void AppSession::Datagrams() {
	Sleeper  sleeper(GATHER_US);
	uint64_t look_at = NowUs() + SECOND_US;
	m_coarse         = {};
	while (!m_media_over) {
		const bool     something = m_media->Wait(sleeper, std::min({m_feed.NextDue(), m_pads.NextDue(), NowUs() + LEAVE_US}));
		const uint64_t now       = NowUs();
		if (something && m_media->Receive(now, [&](const Opened& opened) {
			    const auto& h = opened.header;
			    if (h.channel == Channel::Picture || (h.channel == Channel::Sound && (h.kind == static_cast<uint8_t>(SoundKind::Piece) || h.kind == static_cast<uint8_t>(SoundKind::Surround)))) {
				    m_feed.Receive(now, opened);
			    } else {
				    m_pads.Receive(now, opened);
			    }
		    })) {
			m_line->Heard(now);
			m_heard_at = now;
			m_feed.Tell();
		}
		m_pads.Repeat(now);
		m_feed.Fill(now, *m_media);
		m_media->Flush(now);
		if (now >= look_at) {
			look_at += SECOND_US;
			Look(now);
		}
	}
}

} // namespace KytyLink
