#include "session/linkService.h"

#include "protocol/local.h"
#include "session/bell.h"
#include "session/calendar.h"
#include "session/hostPairing.h"
#include "session/line.h"
#include "session/meeting.h"
#include "session/thread.h"
#include "transport/door.h"
#include "transport/handOver.h"
#include "transport/localSocket.h"
#include "transport/sleeper.h"

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <mutex>
#include <new>
#include <span>
#include <system_error>
#include <utility>

namespace KytyLink {

namespace {

constexpr uint64_t DOOR_US    = 100000;  // as HostSession's
constexpr uint64_t FIRST_US   = 2000000; // for the first message of an app, and of a title
constexpr uint64_t LISTEN_US  = 50000;   // so late an app may hear what is new
constexpr uint64_t SECOND_US  = 1000000;
constexpr uint64_t COMING_US  = 500000;  // between two questions whether a title that was started has ended
constexpr uint64_t GONE_US    = 100000;  // and one whose connection has just ended
constexpr uint64_t BEGINS_US  = 200000;  // between two questions whether a title begins at the system, while its own screen is seen
constexpr uint64_t LEAVES_US  = 10000000; // so long may that take to go when it was told to. Nobody waits for it: it is only heard out
constexpr uint64_t DEVICES_US = 250000;  // so late a title hears that its app's device is not paired any more, and the system's own screen that it may not see it any more
constexpr size_t   MOST_GUESTS = 8;      // who have not said yet what they want, or are just being sent away. All of them know the secret or are paired
constexpr size_t   MOST_GUESTS_OF_ONE = 4; // device: its two apps may each come to the library and to the title at once. All who come by the secret are one
constexpr size_t   MOST_COMERS = 4;      // the same of titles
constexpr char     NOT_ALLOWED[] = "Not allowed"; // for the player
constexpr char     TV_ONLY[]     = "TV only";
constexpr int      AT_ONCE     = 64;     // packets of a title, before something else has its turn
constexpr size_t   TITLES_AT_ONCE = 16;  // and titles to an app
constexpr uint32_t ON_WAY_BYTES   = 128 * 1024; // to one app: pictures may wait, and what goes on may not
constexpr uint32_t MOST_LINES     = 8;   // in the log, in a second. No more than three of them are of apps that are refused, so that these do not push out what goes on

enum class At : uint8_t {
	Nothing,
	Asked,  // TitlesHere::Start has not taken it yet
	Coming, // it was started, or has said that it goes on, and is not attached
	There,  // attached
	Alone,  // it runs and never attaches (TitlesHere::Alone)
	Gone    // its connection has ended without a word, and why is being found out
};

struct Run {
	At          at     = At::Nothing;
	uint32_t    number = 0;
	TitleId     title  = {};
	LibraryText name   = {};
	PlayOn      on     = PlayOn::AsSet;
	TitleNow    now    = {}; // as the title said it last
	std::array<char, 64> who = {}; // the device that wants it to end
	bool        said      = false; // the apps have been told of it. Not of a start to which TitlesHere has not said yes
	bool        calls     = false; // Asked: TitlesHere::Start is just being called
	bool        was_there = false;
	bool        yields    = false; // Attach::yields
	bool        to_end    = false;
	bool        outside   = false;
	bool        no_right  = false; // it is to end because the device that sees it may not any more
	bool        no_answer = false;
	uint64_t    until     = NEVER; // Asked: it is given up; Coming, There and Alone: NoAnswer; Gone: Crashed
	uint64_t    ask_at    = 0;     // Asked: Start; Coming, Gone, Alone: HasEnded; There, and it yields: Begins
	uint32_t    asker     = 0;     // the connection that has no answer yet to its Start
	uint32_t    question  = 0;
};

RunStep StepOf(const Run& run) {
	if (run.at == At::Nothing || !run.said) {
		return RunStep::Nothing;
	}
	return run.no_answer ? RunStep::NoAnswer : run.to_end ? RunStep::Closing : run.at == At::Asked || run.at == At::Coming ? RunStep::Starting : run.at == At::Alone ? RunStep::Running : run.now.step;
}

// The titles as they were at some time. It never changes: another one takes its place.
struct List {
	uint32_t                number = 0; // from 1; another one when a title is new or gone
	uint32_t                newest = 0; // of `changed`
	std::vector<TitleFacts> titles;
	std::vector<uint32_t>   changed; // for each title when: counts up

	[[nodiscard]] const TitleFacts* Find(const TitleId& id) const {
		const auto one = std::find_if(titles.begin(), titles.end(), [&](const TitleFacts& t) { return t.id == id; });
		return one != titles.end() ? &*one : nullptr;
	}
};

// An app's question for a picture. Those for which there was no place are counted at the last one that has one: their numbers are the next ones, and so are their answers.
struct Asks {
	ArtAsk   ask;
	uint32_t later = 0;
};
struct Answered {
	ArtHead    head;
	Descriptor file;
	uint32_t   later = 0;
	bool       said  = false; // the head
	uint32_t   sent  = 0;     // bytes, and then of `later`
};

const char* Words(RunEnd why) {
	constexpr std::array WORDS = {"it is not known how", "the player ended it", "an app closed it", "it crashed", "memory ran out", "it did not start", "it was ended from outside"};
	return WORDS[std::min(static_cast<size_t>(why), WORDS.size() - 1)];
}

const char* Words(RunAnswer what) {
	constexpr std::array WORDS = {"no", "yes", "not allowed", "not on the list", "another one runs", "not yet", "its files are away", "nobody is signed in", "it failed"};
	return WORDS[std::min(static_cast<size_t>(what), WORDS.size() - 1)];
}

} // namespace

struct LinkService::Inside {
	// One connection of an app's.
	struct Slot {
		Inside*               in = nullptr;
		Thread                thread;
		std::atomic<bool>     there {false}; // the thread runs
		std::unique_ptr<Line> line;          // its own, once it does
		Address               from;

		// With Inside::mutex:
		uint32_t                 connection = 0; // counts up; 0: nobody
		bool                     library    = false;
		AppInstance              instance   = {};
		std::optional<PublicKey> device;
		std::array<char, 64>     name    = {}; // from the list of devices
		uint64_t                 said_at = 0;  // the last thing but a sign of life
		std::optional<Close>     go;           // it is to go, and hears this
		bool                     cut = false;  // or nothing
		std::optional<RunReply>  reply;
		std::array<Asks, MOST_ART_ASKS> asks = {};
		size_t                          first = 0, waiting = 0;
		std::optional<Answered>         ready; // the next picture

		// What was said to it, the thread's.
		struct Page {
			std::optional<SystemNow>    now;
			std::shared_ptr<const List> list;
			size_t                      sent = 0; // titles
			uint32_t                    upto = 0; // List::changed
			std::optional<Answered>     art;
			std::optional<uint32_t>     rights;
			bool                        may = false;
		};

		void Run();
		void Library(const Enter& enter);
		void HandOn(std::span<const uint8_t> greeting);
		void Hear(std::span<const uint8_t> message);
		bool Speak(Page& page);
		bool SpeakOfTitles(Page& page);
		bool SpeakOfArt(Page& page);
		bool Say(size_t size) { return line->Say(std::span<const uint8_t>(out).first(size)); }
		[[nodiscard]] bool MayStart() const { return !device || in->settings.titles->MayStart(*device); }

		std::array<uint8_t, MAX_CONTROL>     out;
		std::array<uint8_t, ART_PIECE_BYTES> piece;
	};

	ServiceSettings           settings;
	OwnLock                   lock; // that this is the only one
	FirstMessages             answered;
	std::array<Door, 2>       doors;
	std::array<Address, 2>    at;
	std::atomic<HostPairing*> pairing {nullptr};
	std::atomic<bool>         over {false};
	std::atomic<bool>         off {false};   // and why
	std::atomic<bool>         turns {false}; // the door's thread ends, for there will be other doors
	std::atomic<uint32_t>     rights {0};
	std::atomic<uint32_t>     refused {0};
	uint32_t                  refused_before = 0; // at doors that are closed now
	Thread                    door_thread, title_thread, work_thread;
	Waker                     wake; // the titles' thread
	Bell                      work; // the one that calls TitlesHere
	std::array<Slot, MOST_APPS + MOST_GUESTS> slots;

	std::mutex mutex; // for these, and what is said at Slot. TitlesHere and HostPairing are never called with it, but for the log
	bool       listens     = false;
	std::array<uint16_t, 2> ports = {};
	uint32_t   connections = 0;
	bool       settled     = false;
	uint64_t   settles_at  = 0;
	KytyLink::Run run;
	uint32_t                       runs = 0; // counts them
	std::optional<SystemNow::Last> last;
	uint64_t                       start_at = 0; // no start before that
	TitleId                        left     = {}; // the title that was attached last and has ended
	uint64_t                       left_at  = 0;
	struct Next {
		TitleId     title;
		LibraryText name;
		PlayOn      on;
	};
	std::optional<Next>         next; // to be started when the one that runs has ended
	bool                        end_outside = false;
	std::shared_ptr<const List> list;
	// The title that is attached. Its thread alone closes the socket and reads from it; whoever sends has the mutex.
	LocalSocket title;
	std::shared_ptr<const Descriptor> program;
	uint16_t    reads = 0; // the newest layout of HandOver
	struct OnWay { // a connection that it has not said Taken to
		uint32_t  number = 0;
		TcpSocket kept;
		uint64_t  until = 0;
	};
	OnWay    on_way;
	uint32_t handed = 0;
	bool     hangs  = false; // it did not say Taken in time, and nothing since then
	bool     goes   = false; // what is at `title` is no more than the system's own screen that was told to go. Its thread puts it aside

	// The titles' thread's.
	LocalSocket listening;
	struct Comer { // one that has not said yet which title it is
		LocalSocket socket;
		uint64_t    until = 0;
	};
	std::array<Comer, MOST_COMERS>   comers;
	Comer                            leaves; // the system's own screen, until it is gone
	std::optional<PublicKey>         sees;            // whom HostPairing was told of
	bool                             dropped = false; // and that the title was told to drop
	uint64_t                         devices_at = 0;
	std::array<uint8_t, MAX_CONTROL> in;

	// The thread that calls TitlesHere.
	std::optional<uint64_t> revision;
	uint64_t                alone_at = 0;
	uint64_t                list_at = 0;
	size_t                  turn    = 0; // whose picture is the next one

	std::mutex            log_mutex;
	uint64_t              log_second = 0;
	uint32_t              lines      = 0;
	uint64_t              told_at    = 0; // with the mutex: the last question of an app that came to nothing

	void Doors();
	void Come(std::unique_ptr<Line> caller, const Address& from);
	bool TakeIn(Slot& me, const Enter& enter);

	void Titles();
	void Comes(LocalSocket& socket, std::span<const uint8_t> first);
	bool HearTitle();
	void PutAside(uint64_t now_us);
	void HearOut(uint64_t now_us);
	void Tick(uint64_t now_us);
	void LookAtDevice(uint64_t now_us);
	void SayDoor();

	void Work();
	bool EndOutside();
	bool StartOne(uint64_t& due);
	bool HasOneEnded(uint64_t& due);
	bool LookAtList(uint64_t& due);
	bool LookWhatBegins(uint64_t& due);
	bool LookWhoIsAlone(uint64_t& due);
	bool OneArt();
	[[nodiscard]] std::shared_ptr<const List> Listed(const std::vector<TitleFacts>& titles) const;

	// With the mutex.
	bool                 HasSettled(uint64_t now_us) { return settled = settled || now_us >= settles_at; }
	SystemNow            NowFor(const Slot* slot, bool may) const;
	std::optional<RunReply> Start(const Slot& by, const StartAsk& ask, bool may);
	RunReply             CloseTitle(const Slot& by, const CloseAsk& ask, bool may);
	void                 BeginStart(const Next& what);
	void                 AskToEnd(const std::array<char, 64>& who);
	void                 SayEnd();
	void                 Answer(RunAnswer what, const LibraryText& text = {});
	void                 Ended(RunEnd why, const LibraryText& text);
	void                 Attached(const Attach& attach);
	void                 GiveWay(const TitleId& to, const LibraryText& name);
	void                 TitleGone(const Ending* ending);
	void                 CutOnWay();
	bool                 IsToBeTold(RunAnswer what);

	void Log(const char* format, ...)
#ifdef __GNUC__
	    __attribute__((format(printf, 2, 3)))
#endif
	    ;
};

// A few in a second, whatever comes over the network: what is over that is left out.
void LinkService::Inside::Log(const char* format, ...) {
	{
		const std::lock_guard guard(log_mutex);
		const uint64_t        second = NowUs() / SECOND_US;
		lines                        = second == log_second ? lines + 1 : 1;
		log_second                   = second;
		if (lines > MOST_LINES) {
			return;
		}
	}
	std::array<char, 512> line = {};
	std::va_list          words;
	va_start(words, format);
	std::vsnprintf(line.data(), line.size(), format, words);
	va_end(words);
	settings.titles->Log(line.data());
}

// Of those that come to nothing one in a second: an app may ask as often as it likes.
bool LinkService::Inside::IsToBeTold(RunAnswer what) {
	const uint64_t now = NowUs();
	if (what != RunAnswer::Accepted && now < told_at + SECOND_US) {
		return false;
	}
	told_at = what != RunAnswer::Accepted ? now : told_at;
	return true;
}

// ---- What goes on. With the mutex

SystemNow LinkService::Inside::NowFor(const Slot* slot, bool may) const {
	SystemNow now {.step = StepOf(run), .may_start = may, .last = last};
	if (now.step == RunStep::Nothing) {
		return now;
	}
	now.run     = run.number;
	now.title   = run.title;
	now.name    = run.name;
	now.headset = run.at == At::There || run.at == At::Gone ? run.now.headset : run.on == PlayOn::InHeadset;
	now.alone   = run.at == At::Alone;
	if (run.at == At::There) {
		const auto device = slot != nullptr && slot->device ? std::optional(slot->device->bytes) : std::nullopt;
		now.takes_app     = run.now.takes_app && listens && !hangs;
		now.second        = run.now.second;
		now.watch         = run.now.watch;
		now.other_app     = run.now.app && run.now.device != device; // (one that came in by a secret takes any other such for itself)
	}
	return now;
}

// The answer to the Start that has none yet.
void LinkService::Inside::Answer(RunAnswer what, const LibraryText& text) {
	const uint32_t to = std::exchange(run.asker, 0);
	for (auto& slot: slots) {
		if (to != 0 && slot.connection == to) {
			slot.reply = {.number = run.question, .what = what, .text = text};
		}
	}
}

std::optional<RunReply> LinkService::Inside::Start(const Slot& by, const StartAsk& ask, bool may) {
	const uint64_t          now   = NowUs();
	const TitleFacts* const facts = list != nullptr ? list->Find(ask.title) : nullptr;
	const bool              runs  = run.at == At::There || run.at == At::Alone;
	const auto              say   = [&](RunAnswer what) { return RunReply {.number = ask.number, .what = what}; };
	if (!may) {
		return say(RunAnswer::NotAllowed);
	}
	if (facts == nullptr) {
		return say(RunAnswer::NotListed);
	}
	if (facts->files == TitleFiles::Away) {
		return say(RunAnswer::NoFiles);
	}
	if (!HasSettled(now) || (run.at != At::Nothing && !runs) || run.to_end || (runs && run.now.step == RunStep::Closing)) {
		return say(RunAnswer::NotYet);
	}
	if (ask.ends != (runs ? run.number : 0)) {
		return say(RunAnswer::OtherRun);
	}
	if (now < start_at && !runs) {
		return say(RunAnswer::NotYet);
	}
	const Next what {.title = ask.title, .name = facts->name, .on = ask.on};
	if (runs) {
		next = what;
		AskToEnd(by.name);
		return say(RunAnswer::Accepted);
	}
	BeginStart(what);
	run.asker    = by.connection;
	run.question = ask.number;
	return std::nullopt;
}

// Now it is up to the thread that calls TitlesHere.
void LinkService::Inside::BeginStart(const Next& what) {
	const uint64_t now = NowUs();
	run                = {.at = At::Asked, .number = ++runs, .title = what.title, .name = what.name, .on = what.on, .until = now + settings.times.clears_us, .ask_at = now};
	work.Ring();
}

RunReply LinkService::Inside::CloseTitle(const Slot& by, const CloseAsk& ask, bool may) {
	const auto say = [&](RunAnswer what) { return RunReply {.number = ask.number, .what = what}; };
	if (!may) {
		return say(RunAnswer::NotAllowed);
	}
	if (StepOf(run) == RunStep::Nothing || run.number != ask.run) {
		return say(RunAnswer::OtherRun);
	}
	if (ask.outside) {
		if (!run.no_answer) {
			return say(RunAnswer::NotYet);
		}
		run.to_end    = true;
		run.outside   = true;
		run.no_answer = false;
		run.until     = NowUs() + settings.times.closes_us;
		end_outside   = true;
		work.Ring();
		wake.Ring();
	} else if (run.at == At::Asked && !run.calls) { // nothing of it is there yet
		run.to_end = true;
		Ended(RunEnd::Asked, {});
	} else if (run.at != At::Gone && (!run.to_end || run.no_answer)) { // else it is closing already
		AskToEnd(by.name);
	}
	return say(RunAnswer::Accepted);
}

void LinkService::Inside::AskToEnd(const std::array<char, 64>& who) {
	run.to_end    = true;
	run.no_answer = false;
	run.who       = who;
	run.until     = NowUs() + settings.times.closes_us;
	if (run.at == At::Alone) { // it hears nothing
		end_outside = true;
		work.Ring();
	}
	SayEnd();
	wake.Ring();
}

void LinkService::Inside::SayEnd() {
	std::array<uint8_t, 256> out;
	EndTitle                 end;
	SetText(end.who, run.who.data());
	if (run.at == At::There) {
		title.Send(std::span<const uint8_t>(out).first(WriteEndTitle(end, out)));
	}
}

void LinkService::Inside::Ended(RunEnd why, const LibraryText& text) {
	why = !run.to_end ? why : run.outside || run.no_right ? RunEnd::Stopped : RunEnd::Asked;
	Log("%s has ended: %s", run.title.data(), Words(why));
	last = {.run = run.number, .why = why, .title = run.title, .text = text};
	if (run.no_right) {
		SetText(last->text, NOT_ALLOWED);
	}
	left        = run.was_there ? run.title : left;
	left_at     = run.was_there ? NowUs() : left_at;
	run         = {};
	end_outside = false;
	start_at    = NowUs() + settings.times.start_again_us;
	if (next) {
		BeginStart(*next);
		run.said = true; // the answer was given when the one before was asked to end
		last.reset();
		next.reset();
	}
}

void LinkService::Inside::Attached(const Attach& attach) {
	const bool comes = run.at == At::Asked || run.at == At::Coming;
	const bool same  = (comes && (run.title == attach.title || (attach.goes_on && run.was_there))) || (run.at == At::Gone && attach.goes_on);
	settled          = true;
	if (same) {
		Answer(RunAnswer::Accepted); // it was quicker than the call that has started it
	} else {
		std::optional<SystemNow::Last> before;
		if (run.at == At::Gone) {
			Ended(RunEnd::Crashed, {});
		} else if (comes) { // somebody at the system was quicker with another one
			Log("%s was not started: %s is there", run.title.data(), attach.title.data());
			Answer(RunAnswer::OtherRun);
			before = {.run = run.number, .why = run.to_end ? RunEnd::Asked : RunEnd::NotStarted, .title = run.title};
			before = run.said ? before : std::nullopt;
		}
		run         = {.number = ++runs};
		last        = before;
		end_outside = false;
	}
	const TitleFacts* const facts = list != nullptr ? list->Find(attach.title) : nullptr;
	run.at        = At::There;
	run.title     = attach.title;
	run.name      = attach.name[0] != '\0' || facts == nullptr ? attach.name : facts->name;
	run.now       = {};
	run.said      = true;
	run.was_there = true;
	run.yields    = attach.yields;
	run.no_answer = false;
	run.until     = run.to_end ? NowUs() + settings.times.closes_us : NEVER;
	reads         = attach.handed;
	hangs         = false;
	if (run.yields) {
		work.Ring(); // it looks from now on whether a title begins
	}
}

// The system's own screen is told to go, and from now on this title is what goes on: the apps hear that it is starting, and none of them that something has ended.
void LinkService::Inside::GiveWay(const TitleId& to, const LibraryText& name) {
	Log("%s gives way to %s", run.title.data(), to.data());
	run.who = {};
	SayEnd();
	CutOnWay();
	const uint64_t now = NowUs();
	run   = {.at = At::Coming, .number = ++runs, .title = to, .name = name, .said = true, .until = now + settings.times.starts_us, .ask_at = now + COMING_US};
	goes  = true;
	hangs = false;
	last.reset();
	next.reset();
	end_outside = false;
	wake.Ring();
}

// The connection to the title is over. `ending`: its last word, if it had one.
void LinkService::Inside::TitleGone(const Ending* ending) {
	const uint64_t now = NowUs();
	CutOnWay();
	title.Close();
	program.reset();
	run.now.takes_app = false;
	run.now.app       = false;
	run.now.device.reset();
	if (ending != nullptr && ending->goes_on) {
		run.at     = At::Coming;
		run.ask_at = now + COMING_US;
		run.until  = run.to_end ? run.until : now + settings.times.starts_us;
	} else if (ending != nullptr) {
		Ended(ending->why, ending->text);
	} else if (run.to_end) {
		Ended(RunEnd::Asked, {});
	} else {
		run.at     = At::Gone;
		run.ask_at = now;
		run.until  = now + settings.times.ends_us;
	}
	work.Ring();
}

// The title does not take it, or is gone. All that can be done with it is to end it; the app tries again.
void LinkService::Inside::CutOnWay() {
	if (std::exchange(on_way.number, 0) != 0) {
		on_way.kept.EndForAll();
	}
}

// ---- The door's thread

void LinkService::Inside::Doors() {
	const auto            is   = [](const Address& a) { return a.family != Family::None; };
	const uint64_t        each = is(at[0]) && is(at[1]) ? DOOR_US / 2 : DOOR_US;
	HostPairing* const    list_of = pairing;
	Sleeper               sleeper;
	std::unique_ptr<Line> caller; // the next one
	while (!over && !turns) {
		for (size_t i = 0; i < doors.size() && !over && !turns; i++) {
			if (!is(at[i])) {
				continue;
			}
			if (list_of != nullptr) {
				list_of->Step(NowUs());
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
			refused        = refused_before + static_cast<uint32_t>(doors[0].SentAway() + doors[1].SentAway());
			if (got == Door::Got::App) {
				Come(std::move(caller), from);
			} else if (got == Door::Got::Asks) {
				list_of->Take(doors[i].TakeAsker(), NowUs());
			} else if (got == Door::Got::Refused) {
				Log("%s was refused: %s", AddressText(from).data(), error.Text());
			} else if (error.Any()) {
				sleeper.Until(NowUs() + each);
			}
		}
	}
	if (list_of != nullptr) {
		list_of->Close();
	}
}

// Each has a thread of its own from the first moment on, so that one that says nothing keeps nobody waiting.
void LinkService::Inside::Come(std::unique_ptr<Line> caller, const Address& from) {
	const PublicKey* const key    = caller->Way().Device();
	const auto             device = key != nullptr ? std::optional(*key) : std::nullopt;
	const auto             free   = std::find_if(slots.begin(), slots.end(), [](const Slot& s) { return !s.there; });
	size_t                 own    = 0; // that have not said yet what they want
	{
		const std::lock_guard guard(mutex);
		own = static_cast<size_t>(std::count_if(slots.begin(), slots.end(), [&](const Slot& s) { return s.connection != 0 && !s.library && s.device == device; }));
	}
	if (free == slots.end() || own >= MOST_GUESTS_OF_ONE) { // its connection ends without a word, and it tries again
		return;
	}
	auto& slot = *free;
	slot.thread.Join();
	slot.line = std::move(caller);
	slot.from = from;
	{
		const std::lock_guard guard(mutex);
		connections     = std::max(connections + 1, 1u);
		slot.connection = connections;
		slot.library    = false;
		slot.device     = device;
		slot.name    = {};
		slot.said_at = NowUs();
		slot.go.reset();
		slot.cut = false;
		slot.reply.reset();
		slot.first = slot.waiting = 0;
		slot.ready.reset();
	}
	slot.there = true; // first: it may be over before this returns
	if (!slot.thread.Start<&Slot::Run>(slot, "link app")) {
		slot.there = false;
		slot.line.reset();
		const std::lock_guard guard(mutex);
		slot.connection = 0;
	}
}

// Makes room in the library. False: there is none.
bool LinkService::Inside::TakeIn(Slot& me, const Enter& enter) {
	const std::lock_guard guard(mutex);
	const auto            goes = [&](Slot& slot, bool cut) {
		slot.go  = Closing(CloseReason::Busy);
		slot.cut = cut;
	};
	size_t all = 0, own = 0;
	Slot * quiet = nullptr, *quiet_own = nullptr; // who has said nothing for longest
	for (auto& slot: slots) {
		if (&slot == &me || slot.connection == 0 || !slot.library || slot.go) {
			continue;
		}
		const bool same = me.device == slot.device;
		if (same && slot.instance == enter.instance) { // it is back before we noticed that it was gone
			goes(slot, true);
			continue;
		}
		all++;
		if (same && me.device) {
			own++;
			quiet_own = quiet_own == nullptr || slot.said_at < quiet_own->said_at ? &slot : quiet_own;
		}
		if (const bool sees_title = slot.device && run.now.device == slot.device->bytes; !sees_title) {
			quiet = quiet == nullptr || slot.said_at < quiet->said_at ? &slot : quiet;
		}
	}
	if (own >= MOST_OF_ONE) {
		goes(*quiet_own, false);
	} else if (all >= MOST_APPS) {
		if (quiet == nullptr) {
			return false;
		}
		goes(*quiet, false);
	}
	me.library  = true;
	me.instance = enter.instance;
	me.said_at  = NowUs();
	return true;
}

// ---- An app's thread

void LinkService::Inside::Slot::Run() {
	HostPairing* const list = in->pairing;
	if (device && list != nullptr) {
		for (const auto& one: list->Devices()) {
			if (one.key == *device) {
				const std::lock_guard guard(in->mutex);
				name = one.name;
			}
		}
	}
	std::span<const uint8_t> message;
	Enter                    enter;
	auto                     got = Line::Got::Nothing;
	line->Begin();
	for (const uint64_t until = NowUs() + FIRST_US; got == Line::Got::Nothing && !in->over && NowUs() < until;) {
		got = line->Hear(std::min(until, NowUs() + LISTEN_US), message);
	}
	if (in->over || (device && !list->IsKnown(*device))) { // hung up on, as the door does it
	} else if (got == Line::Got::Message && ReadEnter(message, enter)) {
		Library(enter);
	} else if (got == Line::Got::Message && IsGreeting(message)) {
		HandOn(message);
	} else if (got == Line::Got::Closed) {
		if (device && line->Word().reason == CloseReason::Unpaired) { // it has come only to say this
			list->Left(*device);
		}
		line->Finish({});
	} else if (got != Line::Got::Lost) {
		line->Finish(Closing(CloseReason::Broken, "No greeting"));
	}
	line.reset();
	{
		const std::lock_guard guard(in->mutex);
		connection = 0;
		library    = false;
		ready.reset();
	}
	there = false;
}

// It wants to see the title.
void LinkService::Inside::Slot::HandOn(std::span<const uint8_t> greeting) {
	HandOver::Caller caller {.from = from, .name = name, .size = greeting.size()};
	std::ranges::copy(greeting, caller.greeting.begin());
	const bool may = MayStart();
	Close      no;
	{
		const std::lock_guard guard(in->mutex);
		const auto&           run = in->run;
		if (run.at == At::There && run.yields && !may) { // who sees the system's own screen starts there what he wants
			no = Closing(CloseReason::Other, NOT_ALLOWED);
			if (in->IsToBeTold(RunAnswer::NotAllowed)) {
				in->Log("%s wants to see %s: not allowed", name.data(), run.title.data());
			}
		} else if (run.at == At::There && run.now.takes_app && in->listens && !in->hangs && in->on_way.number == 0) {
			Error          error;
			const uint16_t layout = std::min(in->reads, HandOver::LAYOUT);
			caller.number         = in->handed = std::max(in->handed + 1, 1u);
			if (HandOver::Give(in->title.Get(), layout, line->Way(), caller, in->on_way.kept, error)) {
				in->on_way.number = caller.number;
				in->on_way.until  = NowUs() + in->settings.times.takes_us;
				in->wake.Ring();
			} else {
				in->hangs = true; // until it says something again
				in->Log("an app was not handed to %s: %s", run.title.data(), error.Text());
			}
			return; // in any case it is not ours any more
		} else if (run.at == At::Alone) {
			no = Closing(CloseReason::Other, TV_ONLY);
		} else if (run.at != At::Nothing && run.at != At::Gone && run.said) {
			no = Closing(CloseReason::Broken, "The game is starting");
		} else if (in->HasSettled(NowUs())) {
			no = Closing(CloseReason::TitleEnded, "No game runs");
		} else {
			no = Closing(CloseReason::Broken, "One moment");
		}
	}
	line->Finish(no);
}

void LinkService::Inside::Slot::Library(const Enter& enter) {
	HostPairing* const list = in->pairing;
	Page               page;
	if (!in->TakeIn(*this, enter)) {
		line->Finish(Closing(CloseReason::NoRoom));
		return;
	}
	in->work.Ring(); // it needs the list
	line->Way().KeepShort(ON_WAY_BYTES);
	if (device) {
		list->Came(*device);
	}
	std::optional<Close> word; // none: without one
	for (bool more = false;;) {
		std::span<const uint8_t> message;
		const auto               got = line->Hear(more ? 0 : NowUs() + LISTEN_US, message);
		if (got == Line::Got::Lost) {
			break;
		}
		if (got == Line::Got::Closed) {
			if (device && line->Word().reason == CloseReason::Unpaired) {
				list->Left(*device);
			}
			word = Close {};
			break;
		}
		if (got == Line::Got::Message) {
			Hear(message);
		}
		if (in->over) { // when it is only gone for a moment, the app sees nothing but that, and looks for it again
			word = in->off ? std::optional(Closing(CloseReason::Left, "Switched off")) : std::nullopt;
			break;
		}
		if (const std::lock_guard guard(in->mutex); go) {
			word = cut ? std::nullopt : go;
			break;
		}
		if (device && !list->IsKnown(*device)) {
			word = Closing(CloseReason::Unpaired);
			break;
		}
		more = Speak(page);
	}
	if (device) {
		list->Went(*device);
	}
	{
		const std::lock_guard guard(in->mutex);
		library = false;
	}
	if (word) {
		line->Finish(*word);
	}
}

void LinkService::Inside::Slot::Hear(std::span<const uint8_t> message) {
	StartAsk start;
	CloseAsk close;
	ArtAsk   art;
	if (ReadStartAsk(message, start)) {
		const bool            may = MayStart();
		const std::lock_guard guard(in->mutex);
		said_at           = NowUs();
		const auto answer = in->Start(*this, start, may);
		if (!answer || in->IsToBeTold(answer->what)) {
			in->Log("%s wants to start %s: %s", name[0] != '\0' ? name.data() : "an app", start.title.data(), answer ? Words(answer->what) : "on its way");
		}
		reply = answer ? answer : reply;
	} else if (ReadCloseAsk(message, close)) {
		const bool            may = MayStart();
		const std::lock_guard guard(in->mutex);
		said_at = NowUs();
		reply   = in->CloseTitle(*this, close, may);
		if (in->IsToBeTold(reply->what)) {
			in->Log("%s wants to %s the title: %s", name[0] != '\0' ? name.data() : "an app", close.outside ? "stop" : "close", Words(reply->what));
		}
	} else if (ReadArtAsk(message, art)) {
		bool now = false; // it is no answer to anything that waits
		{
			const std::lock_guard guard(in->mutex);
			said_at = NowUs();
			if (waiting < asks.size()) {
				asks[(first + waiting++) % asks.size()] = {.ask = art};
			} else {
				auto& behind = asks[(first + waiting - 1) % asks.size()];
				now          = art.number != behind.ask.number + behind.later + 1;
				behind.later += now ? 0 : 1;
			}
		}
		in->work.Ring();
		if (now) {
			Say(WriteArtHead({.number = art.number, .lack = ArtLack::ArtLater}, out));
		}
	}
}

// What is new for it, a little at a time. True: there is more.
bool LinkService::Inside::Slot::Speak(Page& page) {
	const uint32_t rights = in->rights;
	if (page.rights != rights) {
		page.rights = rights;
		page.may    = MayStart();
	}
	SystemNow               now;
	std::optional<RunReply> answer;
	{
		const std::lock_guard guard(in->mutex);
		if (!in->HasSettled(NowUs())) {
			return false;
		}
		now    = in->NowFor(this, page.may);
		answer = std::exchange(reply, std::nullopt);
		if (!page.art && ready) {
			page.art = std::move(ready);
			ready.reset();
			in->work.Ring();
		}
	}
	if (page.now != now && Say(WriteSystemNow(now, out))) {
		page.now = now;
	}
	if (answer) {
		Say(WriteRunReply(*answer, out));
	}
	const bool titles = SpeakOfTitles(page);
	return SpeakOfArt(page) || titles;
}

bool LinkService::Inside::Slot::SpeakOfTitles(Page& page) {
	std::shared_ptr<const List> now;
	{
		const std::lock_guard guard(in->mutex);
		now = in->list;
	}
	if (now == nullptr) {
		return false;
	}
	if (page.list == nullptr || page.list->number != now->number) { // another one, from its beginning
		page.sent = 0;
		page.upto = now->newest;
		Say(WriteLibraryHead({.list = now->number, .titles = static_cast<uint32_t>(now->titles.size())}, out));
	}
	page.list = now;
	for (size_t i = 0; i < TITLES_AT_ONCE && page.sent < now->titles.size(); i++) {
		Say(WriteTitleFacts(now->titles[page.sent++], out));
	}
	if (page.sent < now->titles.size()) {
		return true;
	}
	if (page.upto != now->newest) { // some of a list that it has
		for (size_t i = 0; i < now->titles.size(); i++) {
			if (now->changed[i] > page.upto) {
				Say(WriteTitleFacts(now->titles[i], out));
			}
		}
		page.upto = now->newest;
	}
	return false;
}

bool LinkService::Inside::Slot::SpeakOfArt(Page& page) {
	if (!page.art) {
		return false;
	}
	auto& art = *page.art;
	if (!art.said) {
		art.said = true;
		Say(WriteArtHead(art.head, out));
		art.sent = 0;
		return true;
	}
	if (art.file.Is()) {
		const auto part = std::span(piece).first(std::min<size_t>(piece.size(), art.head.bytes - art.sent));
		if (!ReadAll(art.file, part)) { // the disk failed in the middle of it. The app was promised so many bytes: it gets them, and they are no picture
			std::ranges::fill(part, uint8_t {0});
		}
		Say(WriteArtPiece({.number = art.head.number, .offset = art.sent, .bytes = part}, out));
		art.sent += static_cast<uint32_t>(part.size());
		if (art.sent == art.head.bytes) {
			art.file.Close();
			art.sent = 0;
		}
		return true;
	}
	for (int i = 0; i < AT_ONCE && art.sent < art.later; i++) {
		Say(WriteArtHead({.number = art.head.number + ++art.sent, .lack = ArtLack::ArtLater}, out));
	}
	if (art.sent == art.later) {
		page.art.reset();
	}
	return true;
}

// ---- The titles' thread

void LinkService::Inside::Titles() {
	constexpr size_t OF_COMERS = 4; // where they begin among the sockets
	while (!over) {
		std::array<System::Socket, OF_COMERS + MOST_COMERS> all   = {wake.Handle(), listening.Handle(), title.Handle(), leaves.socket.Handle()};
		std::array<bool, OF_COMERS + MOST_COMERS>           ready = {};
		uint64_t                                            due   = NEVER;
		{
			const std::lock_guard guard(mutex);
			due = std::min({on_way.number != 0 ? on_way.until : NEVER, run.at != At::Asked ? run.until : NEVER, run.now.device ? devices_at : NEVER});
		}
		due = std::min(due, leaves.socket.IsOpen() ? leaves.until : NEVER);
		for (size_t i = 0; i < comers.size(); i++) {
			all[OF_COMERS + i] = comers[i].socket.Handle();
			due                = std::min(due, comers[i].socket.IsOpen() ? comers[i].until : NEVER);
		}
		System::WaitForAny(all, ready, due);
		if (ready[0]) {
			wake.Quiet(); // before it is looked at, so that none is lost
		}
		PutAside(NowUs());
		if (ready[2]) { // first: the one that comes may be its next program
			for (int i = 0; i < AT_ONCE && HearTitle(); i++) {
			}
		}
		const uint64_t now = NowUs();
		PutAside(now); // before one that comes is looked at
		HearOut(now);
		for (size_t i = 0; i < comers.size(); i++) {
			auto& comer = comers[i];
			if (ready[OF_COMERS + i]) {
				Descriptor with;
				size_t     size = 0;
				if (comer.socket.Receive(in, size, with) == LocalSocket::Got::Packet) {
					Comes(comer.socket, std::span<const uint8_t>(in).first(size));
				}
				comer.socket.Close();
			} else if (comer.socket.IsOpen() && now >= comer.until) {
				comer.socket.Close();
			}
		}
		if (ready[1]) {
			auto& place = *std::min_element(comers.begin(), comers.end(), [](const Comer& a, const Comer& b) {
				return std::pair(a.socket.IsOpen(), a.until) < std::pair(b.socket.IsOpen(), b.until);
			});
			if (LocalSocket socket; listening.Accept(socket)) { // the one that has been silent for longest goes for it, if there is no room
				place.socket = std::move(socket);
				place.until  = now + FIRST_US;
			}
		}
		Tick(now);
		LookAtDevice(now);
	}
	if (HostPairing* const list_of = pairing; sees && list_of != nullptr) {
		list_of->Went(*std::exchange(sees, std::nullopt));
	}
}

// The first word of one that has come. When it is none, or another title is there, it is hung up on: the caller does that with what is left in `socket`.
void LinkService::Inside::Comes(LocalSocket& socket, std::span<const uint8_t> first) {
	Attach attach;
	if (!ReadAttach(first, attach)) {
		return;
	}
	bool way = false;
	{
		const std::lock_guard guard(mutex);
		if (attach.yields && run.at != At::Nothing && run.title != attach.title) { // a title was quicker
			return;
		}
		way = title.IsOpen() && run.at == At::There && run.yields && !attach.yields;
		if (way) { // nobody has said that this title begins
			GiveWay(attach.title, attach.name);
		}
	}
	if (way) {
		PutAside(NowUs());
	}
	if (title.IsOpen()) {
		return;
	}
	std::array<uint8_t, 64> out;
	const std::lock_guard   guard(mutex);
	Attached(attach);
	title   = std::move(socket);
	program = std::make_shared<const Descriptor>(title.Program());
	dropped = false;
	title.Send(std::span<const uint8_t>(out).first(WriteWelcome({.run = run.number, .door = listens}, out)));
	if (run.to_end) { // since before it was there
		SayEnd();
	}
	Log("%s is there", run.title.data());
}

// False: nothing more is there.
bool LinkService::Inside::HearTitle() {
	Descriptor with;
	size_t     size = 0;
	LocalKind  kind = LocalKind {0};
	const auto got  = title.Receive(in, size, with);
	const auto what = std::span<const uint8_t>(in).first(size);
	if (got == LocalSocket::Got::Nothing) {
		return false;
	}
	std::optional<PublicKey> left;
	{
		const std::lock_guard guard(mutex);
		if (goes) { // in this moment: it is not the title any more
			return false;
		}
		hangs = false; // it says something
		if (got == LocalSocket::Got::Over || !ReadLocalKind(what, kind)) {
			TitleGone(nullptr);
			return false;
		}
		TitleNow    now;
		Taken       taken;
		LocalDevice device;
		Ending      ending;
		if (kind == LocalKind::TitleNow && ReadTitleNow(what, now)) {
			run.now = now;
		} else if (kind == LocalKind::Taken && ReadTaken(what, taken) && taken.number == on_way.number) {
			on_way.number = 0;
			on_way.kept.Close(); // the title has the connection, and notices nothing
		} else if (kind == LocalKind::Left && ReadLocalDevice(what, LocalKind::Left, device)) {
			left = PublicKey {.bytes = device.key};
		} else if (kind == LocalKind::Ending && ReadEnding(what, ending)) {
			TitleGone(&ending);
			return false;
		}
	}
	if (HostPairing* const list_of = pairing; left && list_of != nullptr) {
		list_of->Left(*left);
	}
	return true;
}

// What was told to go makes room for the title that comes.
void LinkService::Inside::PutAside(uint64_t now_us) {
	const std::lock_guard guard(mutex);
	if (std::exchange(goes, false)) {
		leaves = {.socket = std::move(title), .until = now_us + LEAVES_US};
		title.Close();
		program.reset();
	}
}

// Whatever it still says is of no interest. Its end is, for then its socket goes.
void LinkService::Inside::HearOut(uint64_t now_us) {
	Descriptor with;
	size_t     size = 0;
	auto       got  = LocalSocket::Got::Packet;
	while (leaves.socket.IsOpen() && got == LocalSocket::Got::Packet) {
		got = leaves.socket.Receive(in, size, with);
	}
	if (got == LocalSocket::Got::Over || now_us >= leaves.until) {
		leaves.socket.Close();
	}
}

void LinkService::Inside::Tick(uint64_t now_us) {
	const std::lock_guard guard(mutex);
	if (on_way.number != 0 && now_us >= on_way.until) {
		CutOnWay();
		hangs = true;
		Log("%s does not take an app", run.title.data());
	}
	if (run.at == At::Asked || now_us < run.until) { // (the first is given up where it is asked for)
		return;
	}
	run.until = NEVER;
	if (run.at == At::Gone) {
		Ended(RunEnd::Crashed, {});
	} else if (run.at != At::Nothing) {
		run.no_answer = true;
		next.reset(); // what was to come after it is off
		Log("%s does not answer", run.title.data());
	}
}

// Whose device sees the title: for the list of devices, and whether it still may.
void LinkService::Inside::LookAtDevice(uint64_t now_us) {
	HostPairing* const       list_of = pairing;
	std::optional<PublicKey> device;
	uint32_t                 screen = 0; // the run of the system's own, which is only for those who may start titles
	{
		const std::lock_guard guard(mutex);
		if (run.now.device) {
			device = PublicKey {.bytes = *run.now.device};
			screen = run.yields ? run.number : 0;
		}
	}
	devices_at = now_us + DEVICES_US;
	if (screen != 0 && !settings.titles->MayStart(*device)) {
		const std::lock_guard guard(mutex);
		if (run.number == screen && run.at == At::There && !run.to_end) {
			Log("%s ends: its device may not start titles any more", run.title.data());
			run.no_right = true;
			AskToEnd({});
		}
	}
	if (list_of == nullptr) {
		return;
	}
	if (device != sees) {
		if (sees) {
			list_of->Went(*sees);
		}
		if (device) {
			list_of->Came(*device);
		}
		sees    = device;
		dropped = false;
	}
	if (device && !dropped && !list_of->IsKnown(*device)) {
		std::array<uint8_t, 64> out;
		const std::lock_guard   guard(mutex);
		dropped = title.Send(std::span<const uint8_t>(out).first(WriteLocalDevice(LocalKind::Drop, {.key = device->bytes}, out)));
	}
}

// ---- The thread that calls TitlesHere

void LinkService::Inside::Work() {
	while (!over) {
		uint64_t due = NEVER;
		if (!EndOutside() && !StartOne(due) && !HasOneEnded(due) && !LookWhatBegins(due) && !LookAtList(due) && !LookWhoIsAlone(due) && !OneArt()) {
			work.Wait(due);
		}
	}
}

bool LinkService::Inside::EndOutside() {
	TitleId                           id;
	std::shared_ptr<const Descriptor> process;
	{
		const std::lock_guard guard(mutex);
		if (!std::exchange(end_outside, false)) {
			return false;
		}
		id      = run.title;
		process = program; // only of one that is attached
	}
	settings.titles->EndFromOutside(id, process != nullptr ? process->Get() : -1);
	return true;
}

bool LinkService::Inside::StartOne(uint64_t& due) {
	KytyLink::Run what;
	TitleId       before;
	{
		const std::lock_guard guard(mutex);
		if (run.at != At::Asked) {
			return false;
		}
		if (NowUs() < run.ask_at) {
			due = std::min(due, run.ask_at);
			return false;
		}
		run.calls = true;
		what      = run;
		before    = left_at != 0 && NowUs() < left_at + settings.times.clears_us ? left : TitleId {};
	}
	LibraryText           text   = {};
	const RunAnswer       answer = settings.titles->Start(what.title, what.on, before, text);
	const std::lock_guard guard(mutex);
	if (run.at != At::Asked || run.number != what.number) { // it is there already, or another one is
		return true;
	}
	run.calls = false;
	if (answer == RunAnswer::Accepted || answer == RunAnswer::NotYet) {
		Answer(RunAnswer::Accepted);
		last     = run.said ? last : std::nullopt;
		run.said = true;
	}
	const uint64_t now = NowUs();
	if (answer == RunAnswer::Accepted) {
		Log("%s is started", run.title.data());
		run.at     = At::Coming;
		run.ask_at = now + COMING_US;
		run.until  = run.to_end ? run.until : now + settings.times.starts_us;
		wake.Ring(); // the time has another end now
	} else if (run.to_end) {
		Ended(RunEnd::Asked, text);
	} else if (answer == RunAnswer::NotYet && now < run.until) {
		run.ask_at = std::min(now + SECOND_US, run.until);
	} else if (run.said) {
		Ended(RunEnd::NotStarted, text);
	} else { // nobody has heard of it but the one who asked
		const bool known = answer == RunAnswer::NoFiles || answer == RunAnswer::NoScreen;
		Answer(known ? answer : RunAnswer::Failed, text);
		Log("%s was not started: %s", run.title.data(), Words(answer));
		run      = {};
		start_at = now + settings.times.start_again_us;
	}
	return true;
}

bool LinkService::Inside::HasOneEnded(uint64_t& due) {
	KytyLink::Run what;
	{
		const std::lock_guard guard(mutex);
		if (run.at != At::Coming && run.at != At::Gone && run.at != At::Alone) {
			return false;
		}
		if (NowUs() < run.ask_at) {
			due = std::min(due, run.ask_at);
			return false;
		}
		what = run;
	}
	const auto            ended = settings.titles->HasEnded(what.title);
	const std::lock_guard guard(mutex);
	if (run.number != what.number || run.at != what.at) {
		return true;
	}
	if (ended) {
		Ended(run.at == At::Coming && !run.was_there ? RunEnd::NotStarted : ended->why, ended->text);
	} else {
		run.ask_at = NowUs() + (run.at == At::Gone ? GONE_US : run.at == At::Alone && !run.to_end ? SECOND_US : COMING_US);
	}
	return true;
}

// Those that never attach say nothing themselves. Without an app in the library nobody has to know of them, and nobody is asked; the next app hears of it anew.
bool LinkService::Inside::LookWhoIsAlone(uint64_t& due) {
	const uint64_t now    = NowUs();
	uint32_t       number = 0;
	At             at     = At::Nothing;
	{
		const std::lock_guard guard(mutex);
		const bool            looks = std::any_of(slots.begin(), slots.end(), [](const Slot& s) { return s.library; });
		if (run.at == At::Alone && !run.to_end && !looks) {
			run = {};
		}
		if (!(run.at == At::Nothing && looks) && !(run.at == At::Coming && !run.was_there)) {
			return false;
		}
		if (now < alone_at) {
			due = std::min(due, alone_at);
			return false;
		}
		number = runs;
		at     = run.at;
	}
	alone_at         = now + SECOND_US;
	const auto alone = settings.titles->Alone();

	const std::lock_guard guard(mutex);
	if (!alone || !IsTitleId(alone->title) || runs != number || run.at != at || (at == At::Coming && run.title != alone->title)) {
		return true;
	}
	if (at == At::Nothing) {
		const TitleFacts* const facts = list != nullptr ? list->Find(alone->title) : nullptr;
		run = {.number = ++runs, .title = alone->title, .name = alone->name[0] != '\0' || facts == nullptr ? alone->name : facts->name, .said = true};
		last.reset();
	}
	Log("%s runs without the apps", run.title.data());
	run.at        = At::Alone;
	run.was_there = true; // it may still be put away when the next one is started
	run.no_answer = false;
	run.until     = NEVER;
	run.ask_at    = now + SECOND_US;
	if (run.to_end) { // somebody wanted that while it started
		AskToEnd(run.who);
	}
	return true;
}

bool LinkService::Inside::LookWhatBegins(uint64_t& due) {
	uint32_t number = 0;
	{
		const std::lock_guard guard(mutex);
		if (run.at != At::There || !run.yields) {
			return false;
		}
		if (NowUs() < run.ask_at) {
			due = std::min(due, run.ask_at);
			return false;
		}
		run.ask_at = NowUs() + BEGINS_US;
		number     = run.number;
	}
	const auto            begun = settings.titles->Begins();
	const std::lock_guard guard(mutex);
	if (begun && IsTitleId(begun->title) && run.number == number && run.at == At::There) {
		const TitleFacts* const facts = list != nullptr ? list->Find(begun->title) : nullptr;
		GiveWay(begun->title, begun->name[0] != '\0' || facts == nullptr ? begun->name : facts->name);
	}
	return true;
}

bool LinkService::Inside::LookAtList(uint64_t& due) {
	const uint64_t now = NowUs();
	{
		const std::lock_guard guard(mutex);
		if (std::none_of(slots.begin(), slots.end(), [](const Slot& s) { return s.library; })) {
			return false;
		}
	}
	if (now < list_at) {
		due = std::min(due, list_at);
		return false;
	}
	list_at                       = now + SECOND_US;
	const uint64_t          is    = settings.titles->Revision();
	std::vector<TitleFacts> titles;
	if (revision == is || !settings.titles->Titles(titles)) {
		return true;
	}
	revision             = is;
	const auto            other = Listed(titles);
	const std::lock_guard guard(mutex);
	list = other;
	return true;
}

// What an emulator says of its titles, as it may go to an app: each once, and none that has no right id.
std::shared_ptr<const List> LinkService::Inside::Listed(const std::vector<TitleFacts>& titles) const {
	const List* const before = list.get(); // (this thread alone changes it)
	const auto        made   = std::make_shared<List>();
	std::vector<TitleId> ids; // those that are on it, in order
	for (const auto& facts: titles) {
		const auto place = std::ranges::lower_bound(ids, facts.id);
		if (IsTitleId(facts.id) && (place == ids.end() || *place != facts.id) && made->titles.size() < MOST_TITLES) {
			ids.insert(place, facts.id);
			made->titles.push_back(facts);
		}
	}
	const bool same = before != nullptr && std::ranges::equal(before->titles, made->titles, {}, &TitleFacts::id, &TitleFacts::id);
	made->number    = before == nullptr ? 1 : same ? before->number : before->number + 1;
	made->newest    = before == nullptr ? 0 : before->newest;
	made->changed.resize(made->titles.size());
	for (size_t i = 0; i < made->titles.size(); i++) {
		made->titles[i].list = made->number;
		made->changed[i]     = same ? before->changed[i] : 0;
		if (same && before->titles[i] != made->titles[i]) {
			made->changed[i] = before->newest + 1;
			made->newest     = before->newest + 1;
		}
	}
	return made;
}

// One picture, for the next app in turn that has asked.
bool LinkService::Inside::OneArt() {
	Asks              what;
	const TitleFacts* facts = nullptr;
	std::shared_ptr<const List> of;
	uint32_t          who  = 0;
	bool              runs = false;
	{
		const std::lock_guard guard(mutex);
		for (size_t i = 0; i < slots.size() && who == 0; i++) {
			auto& slot = slots[(turn + i) % slots.size()];
			if (slot.library && !slot.ready && slot.waiting != 0) {
				what       = slot.asks[slot.first];
				slot.first = (slot.first + 1) % slot.asks.size();
				slot.waiting--;
				who  = slot.connection;
				turn = (turn + i + 1) % slots.size();
			}
		}
		of   = list;
		runs = run.at != At::Nothing && !run.yields;
	}
	if (who == 0) {
		return false;
	}
	Answered   answer {.head = {.number = what.ask.number, .lack = ArtLack::NoArt}, .file = {}, .later = what.later};
	const auto kind = static_cast<size_t>(what.ask.kind) - 1; // (0 becomes a large one)
	facts           = of != nullptr ? of->Find(what.ask.title) : nullptr;
	if (facts != nullptr && kind < facts->art.size() && facts->art[kind] != 0) {
		TitlesHere::ArtCopy copy;
		answer.head.lack = settings.titles->Art(what.ask.title, what.ask.kind, what.ask.size, what.ask.jpeg, runs, copy);
		if (answer.head.lack == ArtLack::Comes) {
			uint64_t   bytes = 0;
			Descriptor file  = OpenToRead(copy.file, bytes);
			answer.head = {.number = what.ask.number, .coding = copy.coding, .width = copy.width, .height = copy.height, .bytes = static_cast<uint32_t>(std::min<uint64_t>(bytes, UINT32_MAX)), .stamp = copy.stamp};
			std::array<uint8_t, 128> out;
			if (!file.Is()) { // it was deleted in this moment
				answer.head = {.number = what.ask.number, .lack = ArtLack::ArtLater};
			} else if (WriteArtHead(answer.head, out) == 0) { // too large, or nothing in it
				answer.head = {.number = what.ask.number, .lack = ArtLack::NoArt};
			} else {
				answer.file = std::move(file);
			}
		}
	}
	const std::lock_guard guard(mutex);
	for (auto& slot: slots) {
		if (slot.connection == who && slot.library) {
			slot.ready = std::move(answer);
			break;
		}
	}
	return true;
}

// ---- The emulator's calls

LinkService::LinkService(): m_inside(std::make_unique<Inside>()) {
	for (auto& slot: m_inside->slots) {
		slot.in = m_inside.get();
	}
}

LinkService::~LinkService() {
	End(false);
}

bool LinkService::Begin(const ServiceSettings& settings, Error& error) {
	auto& in = *m_inside;
	if (in.title_thread.IsThere() || settings.titles == nullptr || !in.wake.Is() || !CryptoReady(error)) {
		error.Set(in.title_thread.IsThere() ? "it has begun already" : "it has no titles, or the system has too many files open");
		return false;
	}
	if (!in.lock.Take(settings.socket.parent_path() / "service.lock", error) || !in.listening.Listen(settings.socket, error)) {
		in.lock.Release();
		return false;
	}
	in.settings = settings;
	in.pairing  = nullptr;
	in.over     = false;
	in.off      = false;
	{
		const std::lock_guard guard(in.mutex);
		in.listens    = false;
		in.ports      = {};
		in.settled    = false;
		in.settles_at = NowUs() + settings.times.settles_us;
		in.run        = {};
		in.runs       = std::max(in.runs, static_cast<uint32_t>(WallSeconds())); // so that no run of a service before this one is taken for one of its own
		in.start_at   = 0;
		in.left_at    = 0;
		in.hangs      = false;
		in.goes       = false;
		in.last.reset();
		in.next.reset();
		in.list.reset();
	}
	in.revision.reset();
	in.list_at = 0;
	if (!in.title_thread.Start<&Inside::Titles>(in, "link titles") || !in.work_thread.Start<&Inside::Work>(in, "link work")) {
		error.Set("the system has no thread for it");
		in.over = true;
		in.wake.Ring();
		in.title_thread.Join();
		in.listening.Close();
		in.lock.Release();
		return false;
	}
	return true;
}

// The title hears whether apps can come.
void LinkService::Inside::SayDoor() {
	std::array<uint8_t, 64> out;
	if (run.at == At::There) {
		title.Send(std::span<const uint8_t>(out).first(WriteWelcome({.run = run.number, .door = listens}, out)));
	}
}

bool LinkService::Listen(const std::array<Address, 2>& doors, HostPairing* pairing, Error& error) {
	auto& in = *m_inside;
	if (!in.title_thread.IsThere()) {
		error.Set("the service has not begun");
		return false;
	}
	in.turns = true;
	in.door_thread.Join();
	in.turns          = false;
	in.refused_before = in.refused;
	for (auto& door: in.doors) {
		door.Close();
	}
	in.pairing    = pairing;
	in.at         = doors;
	Admits admits = pairing != nullptr ? pairing->Admitted() : Admits {};
	admits.secret = &in.settings.secret;
	bool any = false, open = pairing != nullptr || in.settings.secret.Is();
	for (size_t i = 0; i < doors.size() && open; i++) {
		if (doors[i].family != Family::None) {
			open = in.doors[i].Open(doors[i], admits, in.answered, error);
			any  = true;
		}
	}
	open = open && any && in.door_thread.Start<&Inside::Doors>(in, "link door");
	if (!open) {
		if (!error.Any()) {
			error.Set(any ? "the system has no thread for it, or nobody could be let in" : "there is no address to listen at");
		}
		for (auto& door: in.doors) {
			door.Close();
		}
	}
	const std::lock_guard guard(in.mutex);
	for (size_t i = 0; i < doors.size(); i++) {
		in.ports[i] = open ? in.doors[i].Local().port : uint16_t {0};
	}
	if (std::exchange(in.listens, open) != open) {
		in.SayDoor();
	}
	return open;
}

void LinkService::End(bool off) {
	auto& in = *m_inside;
	if (!in.title_thread.IsThere()) {
		return;
	}
	in.off  = off;
	in.over = true;
	in.door_thread.Join();
	in.wake.Ring();
	in.work.Ring();
	for (auto& slot: in.slots) {
		slot.thread.Join();
	}
	in.title_thread.Join();
	in.work_thread.Join();
	for (auto& door: in.doors) {
		door.Close();
	}
	if (HostPairing* const list_of = in.pairing; list_of != nullptr) {
		list_of->Save();
	}
	std::array<uint8_t, 64> out;
	if (in.title.IsOpen()) {
		in.title.Send(std::span<const uint8_t>(out).first(WriteLeaving({.off = off}, out)));
	}
	in.title.Close();
	in.leaves.socket.Close();
	in.program.reset();
	in.on_way.number = 0;
	in.on_way.kept.Close(); // the title may be about to take it, and then it stands
	for (auto& comer: in.comers) {
		comer.socket.Close();
	}
	in.listening.Close();
	std::error_code ignored;
	std::filesystem::remove(in.settings.socket, ignored);
	in.settings.secret = {};
	in.lock.Release(); // last: from now on another one may make its own
}

void LinkService::RightsChanged() {
	m_inside->rights++;
}

ServiceStatus LinkService::Status() {
	auto&                 in = *m_inside;
	const std::lock_guard guard(in.mutex);
	ServiceStatus         status {.refused = in.refused, .now = in.NowFor(nullptr, false), .listens = in.listens};
	status.apps = static_cast<uint32_t>(std::count_if(in.slots.begin(), in.slots.end(), [](const Inside::Slot& s) { return s.library; }));
	status.ports = in.ports;
	return status;
}

} // namespace KytyLink
