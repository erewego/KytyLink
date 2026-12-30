// The service, titles and apps against each other on this machine (docs/SERVICE.md). Some tests start this program once more, as the service that is killed.
#include "made-up-library.h"
#include "made-up-title.h"
#include "session/appSession.h"
#include "session/hostSession.h"
#include "session/line.h"
#include "session/linkService.h"
#include "session/meeting.h"
#include "session/titleAtService.h"
#include "some-of-them.h"
#include "transport/controlWay.h"
#include "transport/door.h"
#include "transport/handOver.h"
#include "transport/localSocket.h"
#include "transport/sleeper.h"

#include <fcntl.h>
#include <malloc.h>
#include <sodium.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

extern char** environ;

using namespace KytyLink;

namespace {

std::atomic<int> g_failed {0};

void Check(bool ok, const char* what, int line) {
	if (!ok) {
		std::printf("FAILED line %d: %s\n", line, what);
		std::fflush(stdout);
		g_failed++;
	}
}
#define CHECK(x) Check((x), #x, __LINE__)

constexpr uint64_t SECOND = 1000000;
constexpr uint64_t MS     = 1000;
constexpr uint64_t HANGS  = 30 * SECOND; // for what has to come, on a busy machine as well: only what hangs takes that
using Bytes               = std::vector<uint8_t>;

void Pause(uint64_t us) {
	thread_local Sleeper sleeper;
	sleeper.Until(NowUs() + us);
}

template <typename Is>
bool Until(uint64_t most_us, Is is) {
	for (const uint64_t until = NowUs() + most_us; !is();) {
		if (NowUs() >= until) {
			return false;
		}
		Pause(MS);
	}
	return true;
}

SessionSecret Secret() {
	std::array<uint8_t, KEY_BYTES> bytes;
	SessionSecret                  secret;
	Error                          error;
	bytes.fill(7);
	secret.Set(bytes, error);
	return secret;
}

class Folder {
public:
	Folder() {
		std::string name = (std::filesystem::temp_directory_path() / "kytylink-service-XXXXXX").string();
		path             = mkdtemp(name.data());
	}
	~Folder() {
		std::error_code ignored;
		std::filesystem::remove_all(path, ignored);
	}
	Folder(const Folder&)            = delete;
	Folder& operator=(const Folder&) = delete;

	std::filesystem::path path;
};

size_t Descriptors() {
	return static_cast<size_t>(std::distance(std::filesystem::directory_iterator("/proc/self/fd"), std::filesystem::directory_iterator()));
}

size_t InUse() {
#if !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
	const auto m = mallinfo2();
	return m.uordblks + m.hblkhd;
#else
	return 0;
#endif
}

// ---- The parts

// The emulator behind the service, as the test wants it. The hooks are called by the service's thread.
class Titles final: public MadeUpTitles {
public:
	using MadeUpTitles::MadeUpTitles;

	std::mutex                                                      mutex; // for these
	std::function<RunAnswer(const TitleId&, PlayOn, LibraryText&)>  starts  = [](const TitleId&, PlayOn, LibraryText&) { return RunAnswer::Accepted; };
	std::function<std::optional<Ended>()>                           ended   = [] { return std::nullopt; };
	std::function<void(int)>                                        outside = [](int) {};
	std::function<std::optional<Begun>()>                           begins  = [] { return std::nullopt; };
	std::function<std::optional<Begun>()>                           alone   = [] { return std::nullopt; };
	std::vector<PublicKey>                                          may_not;
	std::vector<std::string>                                        log;
	std::function<void()>                                           meanwhile;   // happens while Start is being called, and without the mutex
	TitleId                                                         before = {}; // of the last start
	std::atomic<uint32_t>                                           started {0}, asked {0}, begun {0}, looked {0}, ended_outside {0};
	std::function<ArtLack(ArtCopy&)>                                art; // none: MadeUpTitles

	template <typename Do>
	void With(Do change) {
		const std::lock_guard lock(mutex);
		change();
	}

	RunAnswer Start(const TitleId& title, PlayOn on, const TitleId& left, LibraryText& text) override {
		started++;
		std::function<void()> happens;
		With([&] { happens = meanwhile; });
		if (happens) {
			happens();
		}
		const std::lock_guard lock(mutex);
		before = left;
		return starts(title, on, text);
	}
	std::optional<Ended> HasEnded(const TitleId&) override {
		asked++;
		const std::lock_guard lock(mutex);
		return ended();
	}
	std::optional<Begun> Begins() override {
		begun++;
		const std::lock_guard lock(mutex);
		return begins();
	}
	std::optional<Begun> Alone() override {
		looked++;
		const std::lock_guard lock(mutex);
		return alone();
	}
	void EndFromOutside(const TitleId&, int process) override {
		ended_outside++;
		const std::lock_guard lock(mutex);
		outside(process);
	}
	ArtLack Art(const TitleId& title, ArtKind kind, ArtSize size, bool jpeg, bool runs, ArtCopy& copy) override {
		{
			const std::lock_guard lock(mutex);
			if (art) {
				return art(copy);
			}
		}
		return MadeUpTitles::Art(title, kind, size, jpeg, runs, copy);
	}
	bool MayStart(const PublicKey& device) override {
		const std::lock_guard lock(mutex);
		return std::find(may_not.begin(), may_not.end(), device) == may_not.end();
	}
	void Log(const char* line) override {
		const std::lock_guard lock(mutex);
		log.emplace_back(line);
	}
};

struct NoScreen final: public PairingScreen {
	void ShowCode(const char*, const char*, uint32_t) override {}
	void TakeAway(CodeGone) override {}
	void Paired(const KnownDevice&) override {}
	void Unpaired(const KnownDevice&) override {}
};

// Quick, but for what a test is about.
constexpr ServiceTimes QUICK {.settles_us = 50 * MS, .takes_us = 300 * MS, .clears_us = 5 * SECOND, .starts_us = 5 * SECOND, .closes_us = 2 * SECOND, .ends_us = 500 * MS, .start_again_us = 1};

// A machine with the service, and as many devices paired as a test wants.
class System {
public:
	Folder                   folder;
	Titles                   titles;
	NoScreen                 screen;
	std::vector<DeviceKey>   devices;
	std::unique_ptr<HostPairing> pairing;
	LinkService              service;
	Address                  door = Address::Loopback(Family::V4, 0);
	Error                    error;

	explicit System(size_t titles_count = 3, size_t paired = 0): titles(folder.path, titles_count) {
		KnownDevices known;
		for (size_t i = 0; i < paired; i++) {
			const std::string name = "Device " + std::to_string(i + 1);
			CHECK(devices.emplace_back().Make(error) && known.Add(devices.back().Shown(), name, 1, error));
		}
		CHECK(paired == 0 || known.Store(folder.path / "devices", error));
	}
	[[nodiscard]] std::filesystem::path Socket() const { return folder.path / "title"; }

	void Pair() {
		pairing = std::make_unique<HostPairing>();
		CHECK(pairing->Begin({.key = folder.path / "host-key", .devices = folder.path / "devices"}, "System", screen, error));
	}
	bool Begin(const ServiceTimes& times = QUICK) { return service.Begin({.secret = Secret(), .titles = &titles, .socket = Socket(), .times = times}, error); }
	bool Listen() {
		if (pairing == nullptr) {
			Pair();
		}
		if (!service.Listen({door}, pairing.get(), error)) {
			return false;
		}
		door.port = service.Status().ports[0];
		return true;
	}
	void Run(const ServiceTimes& times = QUICK) { CHECK(Begin(times) && Listen()); }
	[[nodiscard]] Introduction By(size_t device) const { return {devices[device], pairing->Shown()}; }
	RunStep                    Step() { return service.Status().now.step; }
};

// An app's connection to the library, by hand.
class App {
public:
	std::unique_ptr<Line>     line = std::make_unique<Line>();
	std::optional<SystemNow>  now;
	std::optional<LibraryHead> head;
	std::vector<TitleFacts>   titles, coming;
	uint32_t                  heads = 0, singles = 0; // lists, and titles that came by themselves
	std::map<uint32_t, RunReply> replies;
	struct Picture {
		ArtHead  head;
		uint32_t bytes = 0;
		bool     right = true; // in order, and nothing in between
	};
	std::vector<Picture> art;
	bool                 closed = false, lost = false;
	Close                word;

	bool Connect(const Address& to, const Introduction& by) {
		TcpSocket connection;
		Error     error;
		return connection.Connect(to, NowUs() + SECOND, error) && line->Begin(std::move(connection), by, NowUs() + 2 * SECOND, error);
	}
	bool Enter(const Address& to, const Introduction& by = Secret(), uint8_t instance = 1) {
		std::array<uint8_t, 64> out;
		KytyLink::Enter         enter;
		enter.instance.fill(instance);
		return Connect(to, by) && line->Say(std::span<const uint8_t>(out).first(WriteEnter(enter, out)));
	}
	bool Greet(const Address& to, const Introduction& by = Secret()) {
		std::array<uint8_t, MAX_CONTROL> out;
		return Connect(to, by) && line->Say(std::span<const uint8_t>(out).first(WriteAppGreeting(Can(), out)));
	}
	static AppCan Can() { return {.instance = {9}, .width = 1280, .height = 720, .pieces = 2000, .pyrowave = true, .sdr = true}; }

	void Hear(uint64_t us = MS) {
		std::span<const uint8_t> message;
		if (closed || lost) {
			Pause(us);
			return;
		}
		const auto got = line->Hear(NowUs() + us, message);
		if (got == Line::Got::Closed) {
			closed = true;
			word   = line->Word();
			line->Finish({});
		}
		lost = got == Line::Got::Lost;
		if (got == Line::Got::Message) {
			Take(message);
		}
	}
	template <typename Is>
	bool Until(uint64_t most_us, Is is) {
		for (const uint64_t until = NowUs() + most_us; !is();) {
			if (NowUs() >= until) {
				return false;
			}
			Hear();
		}
		return true;
	}
	bool Sees(RunStep step, uint64_t most_us = 3 * SECOND) {
		const bool is = Until(most_us, [&] { return now && now->step == step; });
		if (!is) {
			std::printf("  step %d, run %u, last %d%s\n", now ? static_cast<int>(now->step) : -1, now ? now->run : 0, now && now->last ? static_cast<int>(now->last->why) : -1, closed ? ", closed" : lost ? ", lost" : "");
		}
		return is;
	}
	bool HasList(uint64_t most_us = 3 * SECOND) {
		return Until(most_us, [&] { return now && !titles.empty(); });
	}
	bool Ended(RunEnd why, uint64_t most_us = 3 * SECOND) {
		return Until(most_us, [&] { return now && now->last && now->last->why == why; });
	}
	// The host's answer.
	RunAnswer Start(const char* id, uint32_t ends = 0, PlayOn on = PlayOn::AsSet) {
		return Ask([&](uint32_t number, std::span<uint8_t> out) { return WriteStartAsk({.number = number, .title = IdOf(id), .on = on, .ends = ends}, out); });
	}
	RunAnswer CloseTitle(uint32_t run, bool outside = false) {
		return Ask([&](uint32_t number, std::span<uint8_t> out) { return WriteCloseAsk({.number = number, .run = run, .outside = outside}, out); });
	}
	bool AskArt(uint32_t number, const char* id, ArtKind kind = ArtKind::Icon, ArtSize size = ArtSize::Small) {
		std::array<uint8_t, 128> out;
		return line->Say(std::span<const uint8_t>(out).first(WriteArtAsk({.number = number, .title = IdOf(id), .kind = kind, .size = size}, out)));
	}
	bool Say(std::span<const uint8_t> bytes) { return line->Say(bytes); }
	void Leave() {
		line->Finish(Closing(CloseReason::Left));
		closed = true;
	}

private:
	template <typename Write>
	RunAnswer Ask(Write write) {
		std::array<uint8_t, 128> out;
		const uint32_t           number = ++m_number;
		line->Say(std::span<const uint8_t>(out).first(write(number, std::span<uint8_t>(out))));
		CHECK(Until(3 * SECOND, [&] { return replies.contains(number); }));
		return replies[number].what;
	}
	void Take(std::span<const uint8_t> message) {
		SystemNow   n;
		LibraryHead h;
		TitleFacts  t;
		RunReply    r;
		ArtHead     a;
		ArtPiece    p;
		if (ReadSystemNow(message, n)) {
			now = n;
		} else if (ReadLibraryHead(message, h)) {
			CHECK(now.has_value()); // that comes first
			head = h;
			heads++;
			coming.clear();
			if (h.titles == 0) {
				titles.clear();
			}
		} else if (ReadTitleFacts(message, t)) {
			CHECK(head && t.list == head->list);
			if (coming.size() < head->titles) {
				coming.push_back(t);
				if (coming.size() == head->titles) {
					titles = coming;
				}
			} else {
				singles++;
				const auto one = std::find_if(titles.begin(), titles.end(), [&](const TitleFacts& f) { return f.id == t.id; });
				CHECK(one != titles.end());
				*one = t;
			}
		} else if (ReadRunReply(message, r)) {
			replies[r.number] = r;
		} else if (ReadArtHead(message, a)) {
			CHECK(art.empty() || art.back().head.lack != ArtLack::Comes || art.back().bytes == art.back().head.bytes);
			art.push_back({.head = a});
		} else if (ReadArtPiece(message, p)) {
			CHECK(!art.empty() && art.back().head.number == p.number && art.back().bytes == p.offset);
			art.back().bytes += static_cast<uint32_t>(p.bytes.size());
		}
	}

	uint32_t m_number = 0;
};

// A title with the emulator's end of all this, in this program.
class Title {
public:
	TitleAtService        service;
	HostSession           host;
	std::atomic<uint32_t> asked {0};
	std::atomic<bool>     closes {true}; // when it is asked to
	std::string           who;
	Error                 error;

	explicit Title(const std::filesystem::path& socket, const char* id = "MADE00001", bool goes_on = false, bool yields = false) {
		AtServiceSettings settings {.socket = socket};
		settings.attach.yields = yields;
		SetText(settings.attach.title, id);
		SetText(settings.attach.name, "A title");
		settings.attach.goes_on = goes_on;
		CHECK(service.Begin(settings, error));
		HostSettings here {.secret = Secret(), .service = &service};
		SetText(here.name, "Host");
		CHECK(host.Begin(here, {.width = 640, .height = 360}, error));
		m_draws = std::thread([this] { Draw(); });
	}
	~Title() { End(Ending {.why = RunEnd::Quit}); }

	void Shows(RunStep step, bool takes_app = true) { service.Say({.step = step, .takes_app = takes_app}); }
	// As the emulator ends a title; none: as if it had died.
	void End(const std::optional<Ending>& how) {
		if (!m_draws.joinable()) {
			return;
		}
		m_over = true;
		m_draws.join();
		host.End();
		if (how) {
			service.End(*how);
		} else { // without a word
			service.~TitleAtService();
			new (&service) TitleAtService;
		}
	}
	bool IsAttached(uint64_t most_us = 5 * SECOND) {
		return Until(most_us, [&] { return service.Now() == TitleAtService::State::Attached && service.HasDoor(); });
	}

private:
	void Draw() {
		MadeUpPictures pictures;
		for (uint64_t at = NowUs(); !m_over; at += 16 * MS) {
			Pause(at > NowUs() ? at - NowUs() : 0);
			if (const auto wanted = host.NextPicture(NowUs()); wanted.connection != 0) {
				const auto coded = pictures.Next(wanted);
				host.SendPicture(NowUs(), wanted, pictures.facts, {}, coded);
			}
			if (LibraryText by; service.Asked(by)) {
				who = by.data();
				asked++;
				if (closes) {
					service.Say({.step = RunStep::Closing});
				}
			}
		}
	}

	std::atomic<bool> m_over {false};
	std::thread       m_draws;
};

// The app that sees the title, as it is.
class Viewer {
public:
	AppSession            session {"App"};
	std::atomic<uint32_t> pictures {0};

	Viewer(const Address& to, const Introduction& by): m_draws([this] { Draw(); }) { session.Connect(to, by, {.width = 1280, .height = 720, .most_packets = 2000}); }
	~Viewer() {
		m_over = true;
		m_draws.join();
	}
	bool Connected(uint64_t most_us = 5 * SECOND) {
		const bool is = Until(most_us, [&] { return session.Status().connection != 0; });
		if (!is) {
			const auto s = session.Status();
			std::printf("  not connected: link %d, problem %d, \"%s\"; %s\n", static_cast<int>(s.link), static_cast<int>(s.problem), s.note.data(), session.LastError().Text());
		}
		return is;
	}
	bool Moves(uint32_t more = 10) {
		const uint32_t before = pictures;
		return Until(3 * SECOND, [&] { return pictures >= before + more; });
	}

private:
	void Draw() {
		while (!m_over) {
			const uint64_t now = NowUs();
			if (const auto* picture = session.Player().TakePicture(now, now + 16 * MS); picture != nullptr) {
				pictures++;
				session.Player().Shown(picture->number, now);
			}
			Pause(5 * MS);
		}
	}

	std::atomic<bool> m_over {false};
	std::thread       m_draws;
};

// A title of which each packet is the test's.
class ByHand {
public:
	LocalSocket socket;
	Error       error;

	bool Attach(const std::filesystem::path& at, const char* id = "MADE00001", uint16_t layout = 1) {
		std::array<uint8_t, 512> out;
		KytyLink::Attach         attach {.handed = layout, .title = IdOf(id)};
		return socket.Connect(at, error) && Say(WriteAttach(attach, out), out) && Next(LocalKind::Welcome);
	}
	bool Say(size_t size, std::span<const uint8_t> out) { return socket.Send(out.first(size)); }
	bool Now(const TitleNow& now) {
		std::array<uint8_t, 128> out;
		return Say(WriteTitleNow(now, out), out);
	}
	// Up to one of this kind; it stays in `in`.
	bool Next(LocalKind kind, uint64_t most_us = 2 * SECOND) {
		for (const uint64_t until = NowUs() + most_us; NowUs() < until;) {
			if (!KytyLink::System::WaitFor(socket.Handle(), false, until)) {
				break;
			}
			size = 0;
			const auto got = socket.Receive(in, size, with);
			if (got == LocalSocket::Got::Over) {
				over = true;
				return false;
			}
			LocalKind is = LocalKind {0};
			if (got == LocalSocket::Got::Packet && (HandOver::IsHanded(std::span<const uint8_t>(in).first(size)) ? kind == LocalKind::Handed : ReadLocalKind(std::span<const uint8_t>(in).first(size), is) && is == kind)) {
				return true;
			}
		}
		return false;
	}
	bool IsOver(uint64_t most_us = 2 * SECOND) { return !Next(LocalKind {999}, most_us) && over; }

	std::array<uint8_t, HandOver::MOST_BYTES> in = {};
	size_t                                    size = 0;
	Descriptor                                with;
	bool                                      over = false;
};

// ---- Handing on

// An app and a host's end of a connection, through a door.
struct Two {
	Door          door;
	FirstMessages answered;
	SessionSecret secret = Secret();
	ControlWay    app, host;
	Address       from;
	Error         error;

	Two() {
		CHECK(door.Open(Address::Loopback(Family::V4, 0), {.secret = &secret}, answered, error));
		std::thread other([&] {
			TcpSocket connection;
			Error     why;
			CHECK(connection.Connect(door.Local(), NowUs() + SECOND, why) && app.Begin(std::move(connection), secret, CiphersHere(), NowUs() + 2 * SECOND, why));
		});
		CHECK(door.Next(NowUs() + 2 * SECOND, host, from, error) == Door::Got::App);
		other.join();
	}
};

bool Hears(ControlWay& way, std::span<const uint8_t> what) {
	std::span<const uint8_t> message;
	Error                    error;
	return way.Receive(NowUs() + SECOND, message, error) == ControlWay::Got::Message && std::ranges::equal(message, what);
}

struct Pair { // two sockets, one for each program
	Descriptor service, title;
	Pair() {
		std::array<int, 2> both = {-1, -1};
		CHECK(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, both.data()) == 0);
		service = Descriptor(both[0]);
		title   = Descriptor(both[1]);
	}
	// The next packet, and the descriptor with it.
	Bytes Take(Descriptor& with) const {
		Bytes  packet(HandOver::MOST_BYTES);
		iovec  part {.iov_base = packet.data(), .iov_len = packet.size()};
		alignas(cmsghdr) char beside[CMSG_SPACE(sizeof(int))] = {};
		msghdr message {};
		message.msg_iov        = &part;
		message.msg_iovlen     = 1;
		message.msg_control    = beside;
		message.msg_controllen = sizeof(beside);
		const ssize_t got = recvmsg(title.Get(), &message, MSG_CMSG_CLOEXEC);
		packet.resize(static_cast<size_t>(std::max<ssize_t>(got, 0)));
		if (const cmsghdr* head = CMSG_FIRSTHDR(&message); head != nullptr) {
			int one = -1;
			std::memcpy(&one, CMSG_DATA(head), sizeof(one));
			with = Descriptor(one);
		}
		return packet;
	}
};

HandOver::Caller CallerOf(const Two& two, size_t greeting = 512) {
	HandOver::Caller caller {.from = two.from, .size = greeting, .number = 5};
	SetText(caller.name, "A device");
	std::iota(caller.greeting.begin(), caller.greeting.end(), uint8_t {1});
	return caller;
}

// Both go on where they were: what was said before counts, also a record of which only a part was here, and the numbers of the keys.
void Handing() {
	const size_t before = Descriptors();
	for (const size_t greeting: {size_t {1}, size_t {512}, MAX_CONTROL}) {
		Two                       two;
		Pair                      pair;
		TcpSocket                 kept;
		Error                     error;
		ControlWay                title;
		HandOver::Caller          got;
		Descriptor                with;
		const Bytes               one = {1, 2, 3}, two_ = {4, 5}, three = {6};
		std::span<const uint8_t>  message;
		const auto                hash_keys = [&](ControlWay& host) { // the app gets the same as the host
			const SessionKeys here = host.TakeKeys();
			CHECK(here.Is() && host.Send(one, error) && Hears(two.app, one));
			return two.app.TakeKeys().Session() == here.Session();
		};
		CHECK(two.app.Send(one, error) && Hears(two.host, one) && two.host.Send(two_, error) && Hears(two.app, two_) && hash_keys(two.host));
		CHECK(HandOver::Give(pair.service.Get(), HandOver::LAYOUT, two.host, CallerOf(two, greeting), kept, error) && kept.IsOpen());
		CHECK(!two.host.Send(one, error) && two.host.Receive(0, message, error) == ControlWay::Got::Broken && !two.host.TakeKeys().Is());
		CHECK(two.app.Send(three, error)); // while nobody has it
		Bytes packet = pair.Take(with);
		CHECK(with.Is() && HandOver::IsHanded(packet) && HandOver::Take(packet, with.Release(), title, got, error));
		CHECK(std::ranges::all_of(packet, [](uint8_t b) { return b == 0; }));
		CHECK(got.size == greeting && got.greeting == [&] { auto g = CallerOf(two, greeting).greeting; std::fill(g.begin() + static_cast<std::ptrdiff_t>(greeting), g.end(), uint8_t {0}); return g; }());
		CHECK(got.number == 5 && got.from == two.from && std::strcmp(got.name.data(), "A device") == 0 && title.Device() == nullptr && title.Cipher() == two.app.Cipher());
		kept.Close(); // which nobody notices
		CHECK(Hears(title, three) && title.Send(two_, error) && Hears(two.app, two_) && hash_keys(title) && title.Local() == two.door.Local());
		std::thread end([&] { title.End(NowUs() + SECOND); });
		CHECK(two.app.Receive(NowUs() + SECOND, message, error) == ControlWay::Got::Ended);
		two.app.End(NowUs() + SECOND);
		end.join();
	}
	{ // A part of a record has come: it is looked for in the packet, and the rest comes to the title.
		Two                      two;
		Pair                     pair;
		TcpSocket                kept, relay_app;
		Error                    error;
		ControlWay               title;
		HandOver::Caller         got;
		Descriptor               with;
		std::span<const uint8_t> message;
		const Bytes              large(3000, 9);
		CHECK(two.app.Send(large, error) && Hears(two.host, large));
		CHECK(HandOver::Give(pair.service.Get(), HandOver::LAYOUT, two.host, CallerOf(two), kept, error));
		Bytes      packet = pair.Take(with);
		const auto begun  = [&](size_t size) { // as if so much of the next one had been read by the service
			CHECK(two.app.Send(large, error));
			Bytes      more = packet;
			Bytes      part(size);
			CHECK(::recv(with.Get(), part.data(), part.size(), MSG_WAITALL) == static_cast<ssize_t>(size) || size == 0);
			const auto entry = std::array<uint8_t, 4> {10, 0, static_cast<uint8_t>(size), static_cast<uint8_t>(size >> 8)};
			more.insert(more.end(), entry.begin(), entry.end());
			more.insert(more.end(), part.begin(), part.end());
			const size_t all = more.size() - CONTROL_HEAD_BYTES;
			more[6]          = static_cast<uint8_t>(all);
			more[7]          = static_cast<uint8_t>(all >> 8);
			return more;
		};
		(void)fcntl(with.Get(), F_SETFL, 0); // to wait here; Take sets it back
		Bytes more = begun(700);
		CHECK(HandOver::Take(more, with.Release(), title, got, error) && Hears(title, large));
	}
	{ // Nothing goes over: the connection is over at both ends, whatever the reason.
		const auto refused = [&](auto give) {
			Two                      two;
			TcpSocket                kept;
			Error                    error;
			std::span<const uint8_t> message;
			CHECK(!give(two, kept, error) && error.Any() && !kept.IsOpen() && !two.host.Send(Bytes {1}, error));
			CHECK(two.app.Receive(NowUs() + SECOND, message, error) == ControlWay::Got::Broken);
		};
		Pair pair;
		for (const uint16_t layout: {0, 2, 65535}) {
			refused([&](Two& two, TcpSocket& kept, Error& error) { return HandOver::Give(pair.service.Get(), layout, two.host, CallerOf(two), kept, error); });
		}
		refused([&](Two& two, TcpSocket& kept, Error& error) { return HandOver::Give(pair.service.Get(), 1, two.host, CallerOf(two, 0), kept, error); });
		refused([&](Two& two, TcpSocket& kept, Error& error) { return HandOver::Give(pair.service.Get(), 1, two.host, CallerOf(two, MAX_CONTROL + 1), kept, error); });
		refused([&](Two& two, TcpSocket& kept, Error& error) { return HandOver::Give(-1, 1, two.host, CallerOf(two), kept, error); });
		int full = 0; // nobody reads there
		while (full < 100000 && LocalSocket::Send(pair.service.Get(), Bytes(1000), -1)) {
			full++;
		}
		refused([&](Two& two, TcpSocket& kept, Error& error) { return HandOver::Give(pair.service.Get(), 1, two.host, CallerOf(two), kept, error); });
	}
	CHECK(Descriptors() == before);
}

// Every way in which a packet can be wrong. None is taken, no descriptor stays, and the packet is wiped.
void WrongPackets() {
	Two        two;
	Pair       pair;
	TcpSocket  kept;
	Error      error;
	Descriptor with;
	CHECK(HandOver::Give(pair.service.Get(), HandOver::LAYOUT, two.host, CallerOf(two), kept, error));
	const Bytes  right  = pair.Take(with);
	const size_t before = Descriptors();
	const auto  take  = [&](Bytes packet, int socket) {
		ControlWay       way;
		HandOver::Caller caller;
		Error            why;
		const bool       taken = HandOver::Take(packet, socket, way, caller, why);
		CHECK(std::ranges::all_of(packet, [](uint8_t b) { return b == 0; }) && taken != why.Any() && (taken || (caller.size == 0 && way.Receive(0, *std::make_unique<std::span<const uint8_t>>(), why) == ControlWay::Got::Broken)));
		return taken;
	};
	const auto copy = [&] { return fcntl(with.Get(), F_DUPFD_CLOEXEC, 0); };
	struct Entry {
		uint16_t id;
		size_t   at, size; // with its head
	};
	std::vector<Entry> entries;
	for (size_t at = CONTROL_HEAD_BYTES; at < right.size();) {
		const size_t size = 4 + right[at + 2] + right[at + 3] * size_t {256};
		entries.push_back({static_cast<uint16_t>(right[at] + right[at + 1] * 256), at, size});
		at += size;
	}
	CHECK(entries.size() == 10); // all but the device and the record that has begun
	const auto sized = [](Bytes packet) {
		const size_t all = packet.size() - CONTROL_HEAD_BYTES;
		packet[6]        = static_cast<uint8_t>(all);
		packet[7]        = static_cast<uint8_t>(all >> 8);
		return packet;
	};
	CHECK(take(right, copy()));
	for (const auto& e: entries) {
		const auto from = static_cast<std::ptrdiff_t>(e.at), to = static_cast<std::ptrdiff_t>(e.at + e.size);
		Bytes      without = right;
		without.erase(without.begin() + from, without.begin() + to);
		CHECK(take(sized(without), copy()) == (e.id == 11)); // it goes without a name, and without nothing else
		Bytes shorter = right;                               // by one byte, which is no size for any but the greeting and the name
		shorter.erase(shorter.begin() + to - 1);
		const size_t size  = e.size - 5;
		shorter[e.at + 2]  = static_cast<uint8_t>(size);
		shorter[e.at + 3]  = static_cast<uint8_t>(size >> 8);
		CHECK(take(sized(shorter), copy()) == (e.id == 11 || e.id == 2));
	}
	const auto changed = [&](uint16_t id, size_t at, Bytes to) {
		Bytes packet = right;
		for (const auto& e: entries) {
			if (e.id == id) {
				std::copy(to.begin(), to.end(), packet.begin() + static_cast<std::ptrdiff_t>(e.at + 4 + at));
			}
		}
		return packet;
	};
	CHECK(!take(changed(1, 0, {2, 0}), copy()) && !take(changed(1, 0, {0, 0}), copy()));                                               // another layout
	CHECK(!take(changed(3, 0, {5}), copy()) && !take(changed(5, 0, {0}), copy()) && !take(changed(5, 0, {3}), copy()));                 // no family, no cipher
	CHECK(!take(changed(6, 0, Bytes(32)), copy()) && !take(changed(7, 0, Bytes(32)), copy()) && !take(changed(12, 0, Bytes(4)), copy())); // no keys, no number
	for (const size_t size: {size_t {0}, size_t {1}, size_t {7}, size_t {8}, right.size() - 1}) {
		CHECK(!take(Bytes(right.begin(), right.begin() + static_cast<std::ptrdiff_t>(size)), copy()));
	}
	// What is with it is no connection: nothing, a file, a socket that listens, one of UDP.
	CHECK(!take(right, -1) && !take(right, open("/dev/null", O_RDONLY | O_CLOEXEC)) && !take(right, fcntl(pair.service.Get(), F_DUPFD_CLOEXEC, 0)));
	const int listens = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
	CHECK(listen(listens, 1) == 0 && !take(right, listens) && !take(right, socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0)));
	std::minstd_rand random(4711);
	uint32_t         taken = 0;
	for (int i = 0; i < 20000; i++) { // whatever comes: no crash, and nothing that stays
		Bytes packet = right;
		for (uint32_t n = random() % 4 + 1; n != 0; n--) {
			packet[random() % packet.size()] = static_cast<uint8_t>(random());
		}
		packet.resize(random() % 8 == 0 ? random() % packet.size() : packet.size());
		taken += take(packet, i % 16 == 0 ? copy() : -1) ? 1 : 0;
	}
	CHECK(taken > 0);
	CHECK(Descriptors() == before);
}

// Afterwards the program that gave it has the keys nowhere. The app is another program, or its keys, which are the same, would be found.
[[maybe_unused]] void NoKeysLeft() {
	std::array<int, 2> pipe_ = {-1, -1};
	CHECK(pipe(pipe_.data()) == 0);
	const pid_t app = fork();
	if (app == 0) {
		uint16_t   port = 0;
		TcpSocket  connection;
		ControlWay way;
		Error      error;
		const bool ok = read(pipe_[0], &port, sizeof(port)) == sizeof(port) && connection.Connect(Address::Loopback(Family::V4, port), NowUs() + SECOND, error) &&
		                way.Begin(std::move(connection), Secret(), CiphersHere(), NowUs() + 2 * SECOND, error) && way.Send(Bytes(100, 3), error);
		std::span<const uint8_t> message;
		way.Receive(NowUs() + 20 * SECOND, message, error);
		_exit(ok ? 0 : 1);
	}
	FirstMessages       answered;
	const SessionSecret secret = Secret();
	Door                door;
	Address             from;
	Error               error;
	std::array<uint8_t, KEY_BYTES> opens = {}, seals = {}; // turned over, so that they are not found themselves
	{
		const auto               host = std::make_unique<ControlWay>();
		Pair                     pair;
		TcpSocket                kept;
		std::span<const uint8_t> message;
		CHECK(door.Open(Address::Loopback(Family::V4, 0), {.secret = &secret}, answered, error));
		const uint16_t port = door.Local().port;
		CHECK(write(pipe_[1], &port, sizeof(port)) == sizeof(port));
		CHECK(door.Next(NowUs() + 2 * SECOND, *host, from, error) == Door::Got::App && host->Receive(NowUs() + SECOND, message, error) == ControlWay::Got::Message);
		HandOver::Caller caller {.from = from, .size = 100, .number = 1};
		CHECK(host->Send(Bytes(50, 1), error) && HandOver::Give(pair.service.Get(), HandOver::LAYOUT, *host, caller, kept, error));
		Descriptor with;
		Bytes      packet = pair.Take(with);
		for (size_t at = CONTROL_HEAD_BYTES; at < packet.size(); at += 4 + packet[at + 2] + packet[at + 3] * size_t {256}) {
			for (size_t i = 0; i < KEY_BYTES && (packet[at] == 6 || packet[at] == 7); i++) {
				(packet[at] == 6 ? opens : seals)[i] = static_cast<uint8_t>(~packet[at + 4 + i]);
			}
		}
		Wipe(packet);
		// The connection stands: nothing here was cleared only because it ended.
		const auto places = [&](const std::array<uint8_t, KEY_BYTES>& turned) {
			size_t      found = 0;
			std::FILE*  maps  = std::fopen("/proc/self/maps", "r");
			const int   memory = open("/proc/self/mem", O_RDONLY | O_CLOEXEC);
			std::array<char, 512> line = {};
			static Bytes          part; // (its own bytes are not looked through)
			part.assign(1 << 20, 0);
			while (std::fgets(line.data(), line.size(), maps) != nullptr) {
				unsigned long long begin = 0, end = 0;
				std::array<char, 8> may = {};
				if (std::sscanf(line.data(), "%llx-%llx %7s", &begin, &end, may.data()) != 3 || may[0] != 'r' || may[1] != 'w') {
					continue;
				}
				for (unsigned long long at = begin; at < end; at += part.size() - KEY_BYTES) {
					const ssize_t got = pread(memory, part.data(), std::min<unsigned long long>(part.size(), end - at), static_cast<off_t>(at));
					if (at + part.size() > reinterpret_cast<uintptr_t>(part.data()) && at < reinterpret_cast<uintptr_t>(part.data()) + part.size()) {
						continue;
					}
					for (ssize_t i = 0; i + static_cast<ssize_t>(KEY_BYTES) <= got; i++) {
						size_t same = 0;
						while (same < KEY_BYTES / 2 && part[static_cast<size_t>(i) + same] == static_cast<uint8_t>(~turned[same])) { // half of it would be too much already
							same++;
						}
						found += same == KEY_BYTES / 2 ? 1 : 0;
					}
				}
			}
			std::fclose(maps);
			close(memory);
			return found;
		};
		CHECK(places(opens) == 0 && places(seals) == 0);
		Key known; // that it would be found
		for (size_t i = 0; i < KEY_BYTES; i++) {
			known.bytes[i] = static_cast<uint8_t>(~opens[i]);
		}
		CHECK(places(opens) != 0);
		kept.EndForAll();
	}
	int status = 1;
	waitpid(app, &status, 0);
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
	close(pipe_[0]);
	close(pipe_[1]);
}

// ---- What an app hears

void FirstWords() {
	{ // No service: the title's own door. An Enter is no Greeting there.
		HostSession  host;
		Error        error;
		HostSettings settings {.secret = Secret()};
		settings.doors[0] = Address::Loopback(Family::V4, 0);
		CHECK(host.Begin(settings, {.width = 640, .height = 360}, error));
		App app, other;
		CHECK(app.Enter(host.Door(0)) && app.Until(3 * SECOND, [&] { return app.closed; }) && app.word.reason == CloseReason::Broken);
		Viewer viewer(host.Door(0), Secret());
		CHECK(viewer.Connected());
	}
	System system(3);
	system.Run();
	{ // A service, and nothing runs.
		App app, sees;
		CHECK(app.Enter(system.door) && app.HasList() && app.titles.size() == 3 && std::strcmp(app.titles[1].name.data(), "Made-up 2") == 0);
		CHECK(app.now->step == RunStep::Nothing && app.now->may_start && !app.now->last);
		CHECK(sees.Greet(system.door) && sees.Until(3 * SECOND, [&] { return sees.closed; }) && sees.word.reason == CloseReason::TitleEnded && std::strcmp(sees.word.text.data(), "No game runs") == 0);
	}
	{ // Something else, nothing at all, and rubbish.
		App other, silent, rubbish;
		std::array<uint8_t, 64> out;
		CHECK(other.Connect(system.door, Secret()) && other.Say(std::span<const uint8_t>(out).first(WriteRecentre(out))) && other.Until(3 * SECOND, [&] { return other.closed; }) && other.word.reason == CloseReason::Broken);
		const uint64_t began = NowUs();
		CHECK(silent.Connect(system.door, Secret()) && silent.Until(4 * SECOND, [&] { return silent.closed; }) && silent.word.reason == CloseReason::Broken && NowUs() - began > 1900 * MS && NowUs() - began < 3 * SECOND);
		CHECK(rubbish.Connect(system.door, Secret()) && rubbish.Say(Bytes(100, 1)) && rubbish.Until(3 * SECOND, [&] { return rubbish.lost; }));
	}
	Title title(system.Socket());
	App   app;
	CHECK(title.IsAttached() && app.Enter(system.door) && app.Sees(RunStep::Loading) && !app.now->takes_app && std::strcmp(app.now->name.data(), "A title") == 0 && app.now->title == IdOf("MADE00001"));
	{ // It is there, and is not ready.
		App early;
		CHECK(early.Greet(system.door) && early.Until(3 * SECOND, [&] { return early.closed; }) && early.word.reason == CloseReason::Broken && std::strcmp(early.word.text.data(), "The game is starting") == 0);
	}
	Viewer viewer(system.door, Secret()); // it tries again until the title is ready
	Pause(300 * MS);
	title.Shows(RunStep::Loading);
	CHECK(viewer.Connected() && viewer.Moves() && app.Until(SECOND, [&] { return app.now->takes_app; }));
	title.Shows(RunStep::Running);
	CHECK(app.Sees(RunStep::Running));
	// Whether one can be player 2 there is the title's to know.
	CHECK(app.now->second == PlaceTwo::NotOffered);
	for (const PlaceTwo second: {PlaceTwo::Free, PlaceTwo::Taken, PlaceTwo::Free, PlaceTwo::NotOffered}) {
		title.service.Say({.step = RunStep::Running, .takes_app = true, .second = second});
		CHECK(app.Until(SECOND, [&] { return app.now->second == second; }) && !app.now->watch);
	}
	title.service.Say({.step = RunStep::Running, .takes_app = true, .second = PlaceTwo::Free, .watch = true});
	CHECK(app.Until(SECOND, [&] { return app.now->watch; }));
	{ // Another one that wants to see it hears it from the title itself.
		App second;
		CHECK(second.Greet(system.door) && second.Until(3 * SECOND, [&] { return second.closed; }) && second.word.reason == CloseReason::Busy);
	}
	CHECK(viewer.Moves());
	title.End(Ending {.why = RunEnd::Quit});
	CHECK(app.Ended(RunEnd::Quit) && app.now->step == RunStep::Nothing && Until(2 * SECOND, [&] { return viewer.session.Status().problem == Problem::Ended; }));
}

// In the first seconds nobody hears that nothing runs, and a title that was there is found.
void FirstSeconds() {
	Folder folder;
	System system;
	Title  title(system.Socket());
	title.Shows(RunStep::Running);
	CHECK(title.service.Now() == TitleAtService::State::Alone);
	ServiceTimes times = QUICK;
	times.settles_us   = LinkService::SETTLES_US;
	system.Run(times);
	const uint64_t began = NowUs();
	Viewer         viewer(system.door, Secret());
	App            app, soon;
	CHECK(app.Enter(system.door) && soon.Greet(system.door) && soon.Until(SECOND, [&] { return soon.closed; }) && soon.word.reason == CloseReason::Broken);
	CHECK(app.Until(4 * SECOND, [&] { return app.now.has_value(); }) && app.now->step != RunStep::Nothing && NowUs() - began < 2900 * MS && viewer.Connected());
	System empty;
	empty.Run(times);
	App            waits;
	const uint64_t begun = NowUs();
	CHECK(waits.Enter(empty.door) && waits.Until(5 * SECOND, [&] { return waits.now.has_value(); }) && waits.now->step == RunStep::Nothing && NowUs() - begun > 2800 * MS);
}

// ---- Start and close

void StartAndClose() {
	System                 system(5);
	std::atomic<uint32_t>  on {99};
	std::unique_ptr<Title> title;
	system.titles.starts = [&](const TitleId& id, PlayOn where, LibraryText&) {
		on = static_cast<uint32_t>(where);
		CHECK(id == IdOf("MADE00002") || id == IdOf("MADE00003"));
		return RunAnswer::Accepted;
	};
	system.titles.Change([](auto& all) { all[3].files = TitleFiles::Away; });
	ServiceTimes times  = QUICK;
	times.start_again_us = 500 * MS;
	system.Run(times);
	App app, other;
	CHECK(app.Enter(system.door) && app.HasList() && other.Enter(system.door, Secret(), 2) && other.HasList());
	CHECK(app.Start("NOTTHERE1") == RunAnswer::NotListed && app.Start("MADE00004") == RunAnswer::NoFiles && app.Start("MADE00002", 77) == RunAnswer::OtherRun);
	CHECK(app.CloseTitle(5) == RunAnswer::OtherRun && system.titles.started == 0);
	CHECK(app.Start("MADE00002", 0, PlayOn::InHeadset) == RunAnswer::Accepted && on == 2 && app.Sees(RunStep::Starting) && app.now->headset && !app.now->takes_app);
	const uint32_t run = app.now->run;
	CHECK(run >= 1700000000 && std::strcmp(app.now->name.data(), "Made-up 2") == 0);
	CHECK(other.Sees(RunStep::Starting) && other.Start("MADE00003") == RunAnswer::NotYet && other.Start("MADE00003", run) == RunAnswer::NotYet);
	title = std::make_unique<Title>(system.Socket(), "MADE00002");
	CHECK(app.Sees(RunStep::Loading) && app.now->run == run);
	title->Shows(RunStep::Running);
	CHECK(app.Sees(RunStep::Running) && app.now->run == run && !app.now->headset);

	// Closing it: the title hears it once, whoever else asks.
	CHECK(app.CloseTitle(run + 1) == RunAnswer::OtherRun && app.CloseTitle(run, true) == RunAnswer::NotYet && title->asked == 0);
	CHECK(app.CloseTitle(run) == RunAnswer::Accepted && other.CloseTitle(run) == RunAnswer::Accepted && app.Sees(RunStep::Closing) && Until(SECOND, [&] { return title->asked == 1; }));
	CHECK(app.Start("MADE00003", run) == RunAnswer::NotYet);
	title->End(Ending {.why = RunEnd::Quit});
	CHECK(app.Ended(RunEnd::Asked) && app.now->step == RunStep::Nothing && app.now->run == 0 && app.now->last->run == run && app.now->last->title == IdOf("MADE00002"));

	// Not at once again, and then with another one in its place.
	CHECK(app.Start("MADE00002") == RunAnswer::NotYet);
	Pause(500 * MS);
	CHECK(app.Start("MADE00002") == RunAnswer::Accepted && app.Sees(RunStep::Starting) && !app.now->last && app.now->run == run + 1);
	title = std::make_unique<Title>(system.Socket(), "MADE00002");
	title->Shows(RunStep::Running);
	CHECK(app.Sees(RunStep::Running));
	CHECK(app.Start("MADE00003", 0) == RunAnswer::OtherRun && app.Start("MADE00003", run) == RunAnswer::OtherRun);
	CHECK(app.Start("MADE00003", run + 1) == RunAnswer::Accepted && app.Sees(RunStep::Closing) && app.now->run == run + 1 && Until(SECOND, [&] { return title->asked == 1; }));
	title->End(Ending {.why = RunEnd::Quit});
	CHECK(app.Until(2 * SECOND, [&] { return app.now->step == RunStep::Starting && app.now->run == run + 2; }) && app.now->title == IdOf("MADE00003") && Until(SECOND, [&] { return system.titles.started == 3; }));
	system.titles.With([&] { CHECK(system.titles.before == IdOf("MADE00002")); }); // whose program may still be there

	// It starts itself again: the run stays.
	title = std::make_unique<Title>(system.Socket(), "MADE00003");
	title->Shows(RunStep::Running);
	CHECK(app.Sees(RunStep::Running));
	title->End(Ending {.why = RunEnd::Quit, .goes_on = true});
	CHECK(app.Sees(RunStep::Starting) && app.now->run == run + 2 && !app.now->last);
	title = std::make_unique<Title>(system.Socket(), "MADE00005", true); // whatever its id is now
	title->Shows(RunStep::Running);
	CHECK(app.Sees(RunStep::Running) && app.now->run == run + 2 && app.now->title == IdOf("MADE00005"));

	// It dies: by what the emulator finds, else it has crashed.
	system.titles.With([&] { system.titles.ended = [] { return TitlesHere::Ended {.why = RunEnd::OutOfMemory, .text = {'S', 'o'}}; }; });
	title->End(std::nullopt);
	CHECK(app.Ended(RunEnd::OutOfMemory) && std::strcmp(app.now->last->text.data(), "So") == 0 && app.now->last->run == run + 2);
	system.titles.With([&] { system.titles.ended = [] { return std::nullopt; }; });
	title = std::make_unique<Title>(system.Socket(), "MADE00001"); // somebody at the system
	CHECK(app.Sees(RunStep::Loading) && app.now->run == run + 3 && !app.now->last);
	const uint64_t died = NowUs();
	title->End(std::nullopt);
	CHECK(app.Ended(RunEnd::Crashed) && NowUs() - died > 400 * MS && app.now->step == RunStep::Nothing);
}

constexpr const char* SCREEN = "SCREEN";

// The system's own screen, which is started like a title and goes as soon as one comes.
void GivesWay() {
	System system(3);
	system.titles.Change([](auto& all) { all.insert(all.begin(), TitleFacts {.id = IdOf(SCREEN), .name = {'S', 'c', 'r', 'e', 'e', 'n'}, .screen = true}); });
	system.Run();
	const auto begins = [&](const char* id) {
		system.titles.With([&] {
			system.titles.begins = [id]() -> std::optional<TitlesHere::Begun> { return id != nullptr ? std::optional(TitlesHere::Begun {.title = IdOf(id)}) : std::nullopt; };
		});
	};
	const auto screen = [&] { return std::make_unique<Title>(system.Socket(), SCREEN, false, true); };
	App        app;
	CHECK(app.Enter(system.door) && app.HasList() && app.titles[0].screen && !app.titles[1].screen);

	// It is started, seen, and nobody asks what begins before it is there.
	CHECK(system.titles.begun == 0 && app.Start(SCREEN) == RunAnswer::Accepted && app.Sees(RunStep::Starting));
	auto shown = screen();
	shown->Shows(RunStep::Running);
	CHECK(app.Sees(RunStep::Running) && app.now->title == IdOf(SCREEN));
	const uint32_t run = app.now->run;
	auto           viewer = std::make_unique<Viewer>(system.door, Secret());
	CHECK(viewer->Connected() && viewer->Moves() && Until(SECOND, [&] { return system.titles.begun >= 2; }));

	// Somebody starts a title there: the screen hears that it is to go, and the app that this title is starting, not that anything has ended. It is so also when the screen does not go.
	begins("MADE00002");
	CHECK(app.Until(SECOND, [&] { return app.now->run == run + 1; }) && app.now->step == RunStep::Starting && app.now->title == IdOf("MADE00002") && !app.now->last && !app.now->takes_app);
	CHECK(std::strcmp(app.now->name.data(), "Made-up 2") == 0 && Until(SECOND, [&] { return shown->asked == 1; }));
	const uint32_t so_often = system.titles.begun;
	auto           title    = std::make_unique<Title>(system.Socket(), "MADE00002");
	CHECK(title->IsAttached() && app.Sees(RunStep::Loading) && app.now->run == run + 1);
	title->Shows(RunStep::Running);
	shown->Shows(RunStep::Loading, false); // what it still says changes nothing
	shown->End(Ending {.why = RunEnd::Crashed});
	CHECK(app.Sees(RunStep::Running) && !app.Until(300 * MS, [&] { return app.now->step != RunStep::Running || app.now->last; }) && system.titles.begun == so_often);
	viewer = std::make_unique<Viewer>(system.door, Secret());
	CHECK(viewer->Connected() && viewer->Moves());
	begins(nullptr);

	// While a title is there, or is on its way, the screen does not come in between.
	{
		Error             error;
		TitleAtService    late;
		AtServiceSettings settings {.socket = system.Socket(), .attach = {.title = IdOf(SCREEN), .yields = true}};
		CHECK(late.Begin(settings, error) && late.Now() != TitleAtService::State::Attached && !app.Until(300 * MS, [&] { return app.now->run != run + 1; }));
	}
	CHECK(app.Start(SCREEN) == RunAnswer::OtherRun);

	// And back: the title has ended, and the screen is asked for again.
	title->End(Ending {.why = RunEnd::Quit});
	CHECK(app.Ended(RunEnd::Quit) && app.now->last->run == run + 1);
	CHECK(app.Until(2 * SECOND, [&] { return app.Start(SCREEN) == RunAnswer::Accepted; }));
	shown = screen();
	shown->Shows(RunStep::Running);
	CHECK(app.Sees(RunStep::Running) && app.now->title == IdOf(SCREEN) && app.now->run == run + 2);

	// One that does not get so far as to attach.
	begins("MADE00003");
	CHECK(app.Sees(RunStep::Starting) && app.now->title == IdOf("MADE00003"));
	shown->End(Ending {.why = RunEnd::Quit});
	begins(nullptr);
	system.titles.With([&] { system.titles.ended = [] { return TitlesHere::Ended {.why = RunEnd::Quit, .text = {'N', 'o'}}; }; });
	CHECK(app.Ended(RunEnd::NotStarted) && app.now->last->run == run + 3 && std::strcmp(app.now->last->text.data(), "No") == 0);
	system.titles.With([&] { system.titles.ended = [] { return std::nullopt; }; });

	// Nobody has said that a title begins: it comes, and has its place all the same.
	shown = screen();
	shown->Shows(RunStep::Running);
	CHECK(app.Sees(RunStep::Running) && app.now->title == IdOf(SCREEN));
	title = std::make_unique<Title>(system.Socket(), "MADE00001");
	CHECK(title->IsAttached() && app.Until(SECOND, [&] { return app.now->title == IdOf("MADE00001"); }) && Until(SECOND, [&] { return shown->asked == 1; }));
	shown->End(Ending {.why = RunEnd::Quit});
	title->Shows(RunStep::Running);
	CHECK(app.Sees(RunStep::Running) && app.now->title == IdOf("MADE00001"));
	title->End(Ending {.why = RunEnd::Quit});

	// From the library a title goes in its place as in that of any other; and it is closed like one.
	CHECK(app.Sees(RunStep::Nothing));
	shown = screen();
	shown->Shows(RunStep::Running);
	CHECK(app.Sees(RunStep::Running) && app.Start("MADE00001", app.now->run) == RunAnswer::Accepted && Until(SECOND, [&] { return shown->asked == 1; }));
	shown->End(Ending {.why = RunEnd::Quit});
	CHECK(app.Until(2 * SECOND, [&] { return app.now->step == RunStep::Starting && app.now->title == IdOf("MADE00001"); }));
	title = std::make_unique<Title>(system.Socket(), "MADE00001");
	title->Shows(RunStep::Running);
	CHECK(app.Sees(RunStep::Running));
	title->End(Ending {.why = RunEnd::Quit});
	CHECK(app.Sees(RunStep::Nothing));
	shown = screen();
	shown->Shows(RunStep::Running);
	CHECK(app.Sees(RunStep::Running) && app.CloseTitle(app.now->run) == RunAnswer::Accepted);
	shown->End(Ending {.why = RunEnd::Quit});
	CHECK(app.Ended(RunEnd::Asked));
}

// Who sees the system's own screen can start everything there. So it is for devices that may start titles, also while one is in there; a title is for all of them.
void ScreenRights() {
	System system(2, 2);
	system.Pair();
	system.titles.Change([](auto& all) { all.insert(all.begin(), TitleFacts {.id = IdOf(SCREEN), .name = {'S', 'c', 'r', 'e', 'e', 'n'}, .screen = true}); });
	const auto may_not = [&](bool on) {
		system.titles.With([&] {
			system.titles.may_not.clear();
			if (on) {
				system.titles.may_not.push_back(system.devices[1].Shown());
			}
		});
		system.service.RightsChanged();
	};
	may_not(true);
	system.Run();
	App app;
	CHECK(app.Enter(system.door, system.By(0)) && app.HasList());
	{
		Title screen(system.Socket(), SCREEN, false, true);
		screen.Shows(RunStep::Running);
		CHECK(app.Sees(RunStep::Running) && app.Until(SECOND, [&] { return app.now->takes_app; }));
		Viewer refused(system.door, system.By(1));
		CHECK(Until(2 * SECOND, [&] { return refused.session.Status().problem == Problem::NotStarted; }) && std::strcmp(refused.session.Status().note.data(), "Not allowed") == 0);
		CHECK(refused.session.Status().link == LinkStep::None && screen.host.Status().connection == 0 && screen.asked == 0); // it was not handed on at all, and does not come back by itself
		Viewer viewer(system.door, system.By(0));
		CHECK(viewer.Connected() && viewer.Moves());
		viewer.session.Disconnect();
		CHECK(Until(SECOND, [&] { return screen.host.Status().connection == 0; }));

		// It may, comes in, and then it may not any more: the screen ends, and the word is why.
		may_not(false);
		Viewer other(system.door, system.By(1));
		CHECK(other.Connected() && other.Moves() && Until(SECOND, [&] { return system.service.Status().now.other_app; }));
		Pause(600 * MS);
		CHECK(screen.asked == 0);
		const uint32_t run = app.now->run;
		may_not(true);
		CHECK(Until(SECOND, [&] { return screen.asked == 1; }));
		screen.End(Ending {.why = RunEnd::Quit});
		CHECK(app.Ended(RunEnd::Stopped) && app.now->last->run == run && std::strcmp(app.now->last->text.data(), "Not allowed") == 0);
	}
	// Into a title it gets, as before.
	Title title(system.Socket(), "MADE00001");
	title.Shows(RunStep::Running);
	CHECK(app.Sees(RunStep::Running) && app.Until(SECOND, [&] { return app.now->takes_app; }));
	Viewer viewer(system.door, system.By(1));
	CHECK(viewer.Connected() && viewer.Moves());
	Pause(600 * MS);
	CHECK(title.asked == 0 && title.host.Status().connection != 0);
}

void StartsThatFail() {
	System system(3);
	RunAnswer says = RunAnswer::Failed;
	system.titles.starts = [&](const TitleId&, PlayOn, LibraryText& text) {
		SetText(text, "Some words");
		return says;
	};
	system.Run();
	App app;
	CHECK(app.Enter(system.door) && app.HasList());
	for (const auto& [is, heard]: {std::pair {RunAnswer::Failed, RunAnswer::Failed}, {RunAnswer::NoFiles, RunAnswer::NoFiles}, {RunAnswer::NoScreen, RunAnswer::NoScreen}, {RunAnswer::OtherRun, RunAnswer::Failed}}) {
		system.titles.With([&, answer = is] { says = answer; });
		CHECK(app.Start("MADE00001") == heard && std::strcmp(app.replies.rbegin()->second.text.data(), "Some words") == 0);
		app.Hear(100 * MS);
		CHECK(app.now->step == RunStep::Nothing && !app.now->last); // nothing was ever there
	}
	// The one before is still put away: it is asked again each second, and then it is there.
	system.titles.With([&] { says = RunAnswer::NotYet; });
	const uint32_t before = system.titles.started;
	const uint64_t began  = NowUs();
	CHECK(app.Start("MADE00001") == RunAnswer::Accepted && app.Sees(RunStep::Starting));
	CHECK(app.Until(3 * SECOND, [&] { return system.titles.started == before + 3; }) && NowUs() - began > 1900 * MS && app.now->step == RunStep::Starting);
	system.titles.With([&] { says = RunAnswer::Accepted; });
	CHECK(Until(2 * SECOND, [&] { return system.titles.started == before + 4; }));
	Title title(system.Socket());
	CHECK(app.Sees(RunStep::Loading));
	system.titles.With([&] { CHECK(system.titles.before == TitleId {}); }); // none was there
	title.End(Ending {.why = RunEnd::Quit});
	CHECK(app.Sees(RunStep::Nothing));
	// Too long, and closed meanwhile.
	system.titles.With([&] { says = RunAnswer::NotYet; });
	CHECK(app.Start("MADE00001") == RunAnswer::Accepted && app.Sees(RunStep::Starting) && app.CloseTitle(app.now->run) == RunAnswer::Accepted && app.Ended(RunEnd::Asked) && app.now->step == RunStep::Nothing);
	const uint64_t waits = NowUs();
	CHECK(app.Start("MADE00001") == RunAnswer::Accepted && app.Ended(RunEnd::NotStarted, 8 * SECOND) && NowUs() - waits > 4900 * MS && std::strcmp(app.now->last->text.data(), "Some words") == 0);
}

// One that never comes, one that comes in place of another, and one that does not end.
void NoAnswer() {
	System       system(3);
	ServiceTimes times = QUICK;
	times.starts_us    = SECOND;
	times.closes_us    = SECOND;
	system.Run(times);
	App  app;
	auto starts = [&](const char* id) { return app.Start(id) == RunAnswer::Accepted && app.Sees(RunStep::Starting); };
	CHECK(app.Enter(system.door) && app.HasList() && starts("MADE00001"));
	uint32_t run = app.now->run;
	CHECK(app.Sees(RunStep::NoAnswer) && app.now->run == run && system.titles.asked > 0);
	{ // it comes after all
		Title title(system.Socket(), "MADE00001");
		CHECK(app.Sees(RunStep::Loading) && app.now->run == run);
	}
	CHECK(app.Sees(RunStep::Nothing) && starts("MADE00001") && app.Sees(RunStep::NoAnswer));
	run = app.now->run;
	// Asked to close, nothing answers; then from outside, without a process, and it has ended when the emulator says so.
	CHECK(app.CloseTitle(run) == RunAnswer::Accepted && app.Sees(RunStep::Closing) && app.Sees(RunStep::NoAnswer) && system.titles.ended_outside == 0);
	std::atomic<int> process {5};
	system.titles.With([&] {
		system.titles.outside = [&](int p) {
			process             = p;
			system.titles.ended = [] { return TitlesHere::Ended {.why = RunEnd::Crashed}; };
		};
	});
	CHECK(app.CloseTitle(run, true) == RunAnswer::Accepted && app.Sees(RunStep::Closing) && app.Ended(RunEnd::Stopped) && app.now->step == RunStep::Nothing && process == -1 && system.titles.ended_outside == 1);
	// It ends before it has come.
	CHECK(app.Start("MADE00002") == RunAnswer::Accepted && app.Ended(RunEnd::NotStarted));
	system.titles.With([&] { system.titles.ended = [] { return std::nullopt; }; });

	// Closed while it is on its way: it hears it as soon as it is there.
	CHECK(starts("MADE00001") && app.CloseTitle(app.now->run) == RunAnswer::Accepted && app.Sees(RunStep::Closing));
	{
		Title title(system.Socket(), "MADE00001");
		CHECK(Until(SECOND, [&] { return title.asked == 1; }) && app.Until(200 * MS, [&] { return app.now->step == RunStep::Closing; }));
	}
	CHECK(app.Ended(RunEnd::Asked));

	// Somebody at the system was quicker with another one.
	CHECK(starts("MADE00001"));
	run = app.now->run;
	{
		Title title(system.Socket(), "MADE00003");
		CHECK(app.Sees(RunStep::Loading) && app.now->run == run + 1 && app.now->title == IdOf("MADE00003") && app.now->last && app.now->last->run == run && app.now->last->why == RunEnd::NotStarted &&
		      app.now->last->title == IdOf("MADE00001"));
		title.closes = false;
		title.Shows(RunStep::Running);
		CHECK(app.Sees(RunStep::Running));
		// And that one does not end when it is asked to. What was to come after it is off.
		CHECK(app.Start("MADE00002", run + 1) == RunAnswer::Accepted && app.Sees(RunStep::Closing) && Until(SECOND, [&] { return title.asked == 1; }) && app.Sees(RunStep::NoAnswer));
		CHECK(app.CloseTitle(run + 1) == RunAnswer::Accepted && app.Sees(RunStep::Closing) && Until(SECOND, [&] { return title.asked == 2; }) && app.Sees(RunStep::NoAnswer));
		CHECK(app.CloseTitle(run + 1, true) == RunAnswer::Accepted && Until(SECOND, [&] { return system.titles.ended_outside == 2; }) && process >= 0);
		title.End(std::nullopt);
	}
	CHECK(app.Ended(RunEnd::Stopped) && app.now->step == RunStep::Nothing && app.now->last->run == run + 1);
	app.Hear(200 * MS);
	CHECK(app.now->step == RunStep::Nothing);

	// Quicker still: it is there before the call that starts the one that was asked for has returned. No app has heard of that start yet, so the answer says it, and Now has no run of it.
	std::unique_ptr<Title> quick;
	system.titles.With([&] {
		system.titles.meanwhile = [&] {
			quick = std::make_unique<Title>(system.Socket(), "MADE00003");
			(void)Until(2 * SECOND, [&] { return system.service.Status().now.title == IdOf("MADE00003"); });
		};
	});
	CHECK(app.Start("MADE00001") == RunAnswer::OtherRun && app.Sees(RunStep::Loading) && app.now->title == IdOf("MADE00003") && !app.now->last);
	app.Hear(200 * MS); // the call has returned by now, and changes nothing
	CHECK(app.now->step == RunStep::Loading && app.now->title == IdOf("MADE00003") && !app.now->last);
	system.titles.With([&] { system.titles.meanwhile = {}; });
	quick->End(Ending {.why = RunEnd::Quit});
	CHECK(app.Sees(RunStep::Nothing));
}

// One that runs at the system and never attaches: apps see that it runs, and close it, by the same rules as any other.
void RunsAlone() {
	System       system(3);
	ServiceTimes times = QUICK;
	times.closes_us    = SECOND;
	system.Run(times);
	const auto runs = [&](const char* id, bool goes = true) { // and ends when it is ended from outside
		system.titles.With([&, id, goes] {
			system.titles.alone   = [id] { return TitlesHere::Begun {.title = IdOf(id)}; };
			system.titles.ended   = [] { return std::nullopt; };
			system.titles.outside = [&, goes](int process) {
				CHECK(process == -1);
				if (goes) {
					system.titles.alone = [] { return std::nullopt; };
					system.titles.ended = [] { return TitlesHere::Ended {.why = RunEnd::Stopped}; };
				}
			};
		});
	};
	runs("MADE00002");
	Pause(1200 * MS);
	CHECK(system.titles.looked == 0); // for nobody
	App app;
	CHECK(app.Enter(system.door) && app.HasList() && app.Sees(RunStep::Running) && app.now->alone && !app.now->takes_app && app.now->title == IdOf("MADE00002") &&
	      std::strcmp(app.now->name.data(), "Made-up 2") == 0 && !app.now->last);
	uint32_t run = app.now->run;
	{ // Who wants to see it all the same reads why not.
		App viewer;
		CHECK(viewer.Greet(system.door) && viewer.Until(SECOND, [&] { return viewer.closed; }) && viewer.word.reason == CloseReason::Other && std::string_view(viewer.word.text.data()) == "TV only");
	}
	CHECK(app.CloseTitle(run + 1) == RunAnswer::OtherRun && app.CloseTitle(run, true) == RunAnswer::NotYet && system.titles.ended_outside == 0);
	CHECK(app.CloseTitle(run) == RunAnswer::Accepted && app.Ended(RunEnd::Asked) && app.now->step == RunStep::Nothing && app.now->last->run == run && system.titles.ended_outside == 1);

	// Another one in its place, which begins when it is gone. It is one of them, too: the start keeps its run.
	runs("MADE00002");
	CHECK(app.Sees(RunStep::Running) && app.now->alone && app.now->run == run + 1 && !app.now->last);
	system.titles.With([&] {
		system.titles.starts = [&](const TitleId& id, PlayOn, LibraryText&) {
			system.titles.alone = [id] { return TitlesHere::Begun {.title = id}; };
			system.titles.ended = [] { return std::nullopt; };
			return RunAnswer::Accepted;
		};
	});
	CHECK(app.Start("MADE00003") == RunAnswer::OtherRun && app.Start("MADE00003", run + 1) == RunAnswer::Accepted);
	CHECK(app.Until(4 * SECOND, [&] { return app.now->run == run + 2 && app.now->step == RunStep::Running; }) && app.now->alone && app.now->title == IdOf("MADE00003"));
	system.titles.With([&] { CHECK(system.titles.before == IdOf("MADE00002")); });

	// It does not go: as with any other the player is asked, and then it is ended once more.
	runs("MADE00003", false);
	run += 2;
	CHECK(app.CloseTitle(run) == RunAnswer::Accepted && app.Sees(RunStep::Closing) && app.Sees(RunStep::NoAnswer) && app.now->alone && system.titles.ended_outside == 3);
	runs("MADE00003");
	CHECK(app.CloseTitle(run, true) == RunAnswer::Accepted && app.Ended(RunEnd::Stopped) && system.titles.ended_outside == 4);

	// It ends by itself: why, the emulator says.
	runs("MADE00001");
	CHECK(app.Sees(RunStep::Running) && app.now->alone);
	system.titles.With([&] {
		system.titles.alone = [] { return std::nullopt; };
		system.titles.ended = [] { return TitlesHere::Ended {.why = RunEnd::Quit}; };
	});
	CHECK(app.Ended(RunEnd::Quit) && app.now->step == RunStep::Nothing);

	// Without an app nobody is asked, and nothing of it is kept.
	runs("MADE00001");
	CHECK(app.Sees(RunStep::Running));
	run      = app.now->run;
	app.line = std::make_unique<Line>();
	CHECK(Until(3 * SECOND, [&] { return system.service.Status().now.step == RunStep::Nothing; }));
	const uint32_t looked = system.titles.looked;
	Pause(1200 * MS);
	CHECK(system.titles.looked == looked);
	{ // one that takes part comes meanwhile
		Title title(system.Socket(), "MADE00002");
		title.Shows(RunStep::Running);
		App late;
		CHECK(late.Enter(system.door) && late.Sees(RunStep::Running) && !late.now->alone && late.now->title == IdOf("MADE00002"));
	}
}

// ---- Who may what

void Rights() {
	System system(2, 3);
	system.Pair();
	system.titles.may_not.push_back(system.devices[1].Shown());
	system.Run();
	App may, may_not;
	CHECK(may.Enter(system.door, system.By(0)) && may_not.Enter(system.door, system.By(1), 2) && may.HasList() && may_not.HasList() && may.now->may_start && !may_not.now->may_start);
	CHECK(may_not.Start("MADE00001") == RunAnswer::NotAllowed && system.titles.started == 0 && may.Start("MADE00001") == RunAnswer::Accepted);
	Title title(system.Socket());
	title.Shows(RunStep::Running);
	CHECK(may_not.Sees(RunStep::Running) && may_not.CloseTitle(may_not.now->run) == RunAnswer::NotAllowed && may_not.CloseTitle(may_not.now->run, true) == RunAnswer::NotAllowed && title.asked == 0);
	// Now it may, and is told.
	system.titles.With([&] { system.titles.may_not.clear(); });
	system.service.RightsChanged();
	CHECK(may_not.Until(SECOND, [&] { return may_not.now->may_start; }));

	// It sees the title: the others are told that another one does, and it is on the list as connected.
	const auto connected = [&](size_t i) { return system.pairing->Devices()[i].connected; };
	may_not.Leave();
	CHECK(Until(SECOND, [&] { return !connected(1); }) && connected(0) && !connected(2));
	Viewer viewer(system.door, system.By(2));
	CHECK(viewer.Connected() && viewer.Moves() && may.Until(SECOND, [&] { return may.now->other_app; }) && Until(SECOND, [&] { return connected(2); }) && title.host.Status().device == system.devices[2].Shown());
	App own;
	CHECK(own.Enter(system.door, system.By(2), 3) && own.HasList() && !own.now->other_app);
	// Closed by its name.
	title.closes = false;
	CHECK(own.CloseTitle(own.now->run) == RunAnswer::Accepted && Until(SECOND, [&] { return title.asked == 1; }) && title.who == "Device 3");
	// It is taken off the list: both of its connections end, and nobody else's.
	Error error;
	CHECK(system.pairing->Remove(system.devices[2].Shown(), error) && own.Until(SECOND, [&] { return own.closed; }) && own.word.reason == CloseReason::Unpaired);
	CHECK(Until(2 * SECOND, [&] { return viewer.session.Status().problem == Problem::Unpaired; }) && !may.closed && Until(SECOND, [&] { return title.host.Status().connection == 0; }));
	CHECK(may.Until(SECOND, [&] { return !may.now->other_app; }));
	// One that unpairs this system, over the library and as the first word.
	std::array<uint8_t, 64> out;
	CHECK(may.Say(std::span<const uint8_t>(out).first(WriteClose({.reason = CloseReason::Unpaired}, out))) && Until(2 * SECOND, [&] { return !system.pairing->IsKnown(system.devices[0].Shown()); }));
	App says;
	CHECK(says.Connect(system.door, system.By(1)) && says.Say(std::span<const uint8_t>(out).first(WriteClose({.reason = CloseReason::Unpaired}, out))) &&
	      Until(2 * SECOND, [&] { return !system.pairing->IsKnown(system.devices[1].Shown()); }) && system.pairing->Devices().empty());
}

// One that unpairs the system while it sees the title: the title hears it, and the service has the list.
void LeftAtTitle() {
	System system(1, 1);
	system.Run();
	Title title(system.Socket());
	title.Shows(RunStep::Running);
	App app;
	CHECK(title.IsAttached() && Until(SECOND, [&] { return system.service.Status().now.takes_app; }));
	CHECK(app.Greet(system.door, system.By(0)));
	app.Hear(200 * MS); // (it answers nothing, so the title waits for what comes after the greetings)
	std::array<uint8_t, 64> out;
	CHECK(app.Say(std::span<const uint8_t>(out).first(WriteClose({.reason = CloseReason::Unpaired}, out))));
	CHECK(Until(3 * SECOND, [&] { return !system.pairing->IsKnown(system.devices[0].Shown()); }));
}

// ---- The list and the pictures

void ListChanges() {
	System system(1000);
	system.titles.Change([](auto& all) { // what an emulator should not say
		all.insert(all.begin(), all[0]);
		all[5].id = {};
		all.push_back(MadeUpTitles::Made(5000));
	});
	system.Run();
	App app;
	CHECK(app.Enter(system.door) && app.HasList() && app.titles.size() == 1000 && app.heads == 1 && app.head->list == 1);
	system.titles.Change([](auto& all) { all[7].last_played_s = 5; }); // one of them: that one comes, and no list
	CHECK(app.Until(3 * SECOND, [&] { return app.singles == 1; }) && app.heads == 1);
	system.titles.Change([](auto& all) { all.resize(3); });
	CHECK(app.Until(3 * SECOND, [&] { return app.titles.size() == 2; }) && app.heads == 2 && app.head->list == 2); // (one of the three is there twice)
	system.titles.Change([](auto& all) { all.clear(); });
	CHECK(app.Until(3 * SECOND, [&] { return app.heads == 3 && app.titles.empty(); }));
	system.titles.Change([](auto&) {}); // nothing new
	app.Hear(1500 * MS);
	CHECK(app.heads == 3 && app.singles == 1);
}

void Pictures() {
	System system(20);
	system.Run();
	App app;
	CHECK(app.Enter(system.door) && app.HasList());
	CHECK(app.AskArt(1, "MADE00001") && app.AskArt(2, "MADE00002", ArtKind::Background, ArtSize::Large) && app.AskArt(3, "MADE00004", ArtKind::Logo) && app.AskArt(4, "NOTTHERE1") && app.AskArt(5, "MADE00001", ArtKind {9}));
	const auto done = [&](size_t count) { return app.Until(10 * SECOND, [&] { return app.art.size() == count && (app.art.back().head.lack != ArtLack::Comes || app.art.back().bytes == app.art.back().head.bytes); }); };
	CHECK(done(5) && app.art[0].head.width == 256 && app.art[0].head.stamp == 1 && app.art[1].head.width == 1920 && app.art[1].head.bytes > 6000000);
	CHECK(app.art[2].head.lack == ArtLack::NoArt && app.art[3].head.lack == ArtLack::NoArt && app.art[4].head.lack == ArtLack::NoArt);
	app.art.clear();
	CHECK(app.AskArt(6, "MADE00001", ArtKind::Start) && app.AskArt(7, "MADE00003", ArtKind::Start) && done(2) && app.art[0].head.width == 1280 && app.art[0].head.stamp == 4 && app.art[1].head.lack == ArtLack::NoArt);
	app.art.clear();
	// More questions than may wait: each has its answer, in their order, and what goes on is not held up.
	system.titles.With([&] { system.titles.art = [](TitlesHere::ArtCopy&) { Pause(20 * MS); return ArtLack::NoArt; }; });
	for (uint32_t i = 8; i < 108; i++) {
		CHECK(app.AskArt(i, "MADE00001"));
	}
	CHECK(done(100));
	uint32_t later = 0;
	for (uint32_t i = 0; i < 100 && i < app.art.size(); i++) {
		CHECK(app.art[i].head.number == 8 + i);
		later += app.art[i].head.lack == ArtLack::ArtLater ? 1 : 0;
	}
	CHECK(later >= 60 && later <= 84);
	// What the emulator gives and cannot be: too large, empty, gone, too wide.
	const auto file = [&](size_t bytes) {
		const auto path = system.folder.path / "odd";
		std::ofstream(path, std::ios::binary).write(std::string(bytes, 'x').data(), static_cast<std::streamsize>(bytes));
		return path;
	};
	const auto gives = [&](const std::filesystem::path& path, uint32_t width, ArtLack heard) {
		app.art.clear();
		system.titles.With([&] { system.titles.art = [=](TitlesHere::ArtCopy& copy) { copy = {.width = width, .height = 10, .stamp = 5, .file = path}; return ArtLack::Comes; }; });
		static uint32_t number = 1000;
		CHECK(app.AskArt(number++, "MADE00001") && done(1) && app.art[0].head.lack == heard);
	};
	gives(file(MOST_ART_BYTES), 100, ArtLack::Comes);
	gives(file(MOST_ART_BYTES + 1), 100, ArtLack::NoArt);
	gives(file(0), 100, ArtLack::NoArt);
	gives(file(10), 1921, ArtLack::NoArt);
	gives(system.folder.path / "nothing", 100, ArtLack::ArtLater);
	gives(system.folder.path, 100, ArtLack::ArtLater);
}

// 8 apps that each take a picture of 8 MiB slowly: what goes on comes all the same, and the service has no more in its memory than before.
void SlowPictures() {
	System     system(3);
	const auto path = system.folder.path / "large";
	std::ofstream(path, std::ios::binary).write(std::string(MOST_ART_BYTES, 'x').data(), MOST_ART_BYTES);
	system.titles.art = [=](TitlesHere::ArtCopy& copy) { copy = {.width = 1920, .height = 1080, .stamp = 5, .file = path}; return ArtLack::Comes; };
	system.Run();
	std::vector<std::unique_ptr<App>> apps;
	for (uint8_t i = 0; i < LinkService::MOST_APPS; i++) {
		CHECK(apps.emplace_back(std::make_unique<App>())->Enter(system.door, Secret(), static_cast<uint8_t>(i + 1)) && apps.back()->HasList());
	}
	const size_t before = InUse();
	for (auto& app: apps) {
		CHECK(app->AskArt(1, "MADE00001"));
	}
	size_t         most  = 0;
	const uint64_t until = NowUs() + 60 * SECOND;
	bool           told  = false;
	std::unique_ptr<Title> title;
	const auto     whole = [](const auto& app) { return app->art.size() == 1 && app->art[0].bytes == MOST_ART_BYTES; };
	while (NowUs() < until && !std::all_of(apps.begin(), apps.end(), whole)) {
		for (auto& app: apps) {
			for (int i = 0; i < 40; i++) {
				app->Hear(0);
			}
		}
		if (title == nullptr && apps[0]->art.size() == 1 && apps[0]->art[0].bytes > MOST_ART_BYTES / 4) {
			title = std::make_unique<Title>(system.Socket());
		}
		told = told || (apps[0]->now->step == RunStep::Loading && apps[0]->art[0].bytes < MOST_ART_BYTES);
		most = std::max(most, InUse());
		Pause(2 * MS);
	}
	CHECK(std::all_of(apps.begin(), apps.end(), whole) && told);
	std::printf("8 pictures of 8 MiB on their way: %zu KB more in use\n", (most - std::min(most, before)) / 1024);
	CHECK(most < before + 2000000); // (a title came meanwhile, with its connection)
}

// ---- Bounds

void Bounds() {
	System system(2, 6);
	system.Run();
	const size_t                      descriptors = Descriptors();
	std::vector<std::unique_ptr<App>> apps;
	const auto                        enter = [&](const Introduction& by, uint8_t instance) {
		return apps.emplace_back(std::make_unique<App>())->Enter(system.door, by, instance) && apps.back()->HasList();
	};
	const auto closed = [&](size_t i) { return apps[i]->Until(SECOND, [&] { return apps[i]->closed; }) && apps[i]->word.reason == CloseReason::Busy; };
	const auto stays  = [&](size_t i) {
		apps[i]->Hear(100 * MS);
		return !apps[i]->closed && !apps[i]->lost;
	};
	CHECK(enter(system.By(0), 1) && enter(system.By(0), 2) && enter(system.By(0), 3)); // the third one of a device: the first goes
	CHECK(closed(0) && stays(1) && stays(2) && system.service.Status().apps == 2);
	CHECK(enter(system.By(0), 2) && apps[1]->Until(SECOND, [&] { return apps[1]->lost; }) && stays(2) && stays(3)); // the same app again: its own goes, without a word
	CHECK(enter(system.By(1), 2) && stays(3));                                                                     // the same number from another device is not the same app
	apps[2]->AskArt(1, "MADE00001");
	for (const size_t device: {1, 2, 2, 3, 3}) {
		CHECK(enter(system.By(device), static_cast<uint8_t>(10 + apps.size())));
	}
	CHECK(system.service.Status().apps == 8);
	// All have one more to go: whoever has said nothing for longest, but not the device that sees the title.
	ByHand title;
	CHECK(title.Attach(system.Socket()) && title.Now({.step = RunStep::Running, .takes_app = true, .app = true, .device = system.devices[0].Shown().bytes}) && apps[2]->Sees(RunStep::Running));
	CHECK(enter(system.By(4), 77) && system.service.Status().apps == 8 && closed(4) && stays(2) && stays(3));
	for (auto& app: apps) {
		app->Leave();
	}
	apps.clear();
	title.socket.Close();
	CHECK(Until(3 * SECOND, [&] { return system.service.Status().apps == 0 && Descriptors() == descriptors; }));
}

// A device that comes again and again and says nothing has some of the places for that, and another one still gets in.
void Crowd() {
	System system(2, 2);
	system.Run();
	App own;
	CHECK(own.Enter(system.door, system.By(0)) && own.HasList());
	for (const bool by_secret: {false, true}) {
		const uint64_t                    began = NowUs();
		std::vector<std::unique_ptr<App>> silent;
		for (int i = 0; i < 24; i++) {
			CHECK(silent.emplace_back(std::make_unique<App>())->Connect(system.door, by_secret ? Introduction(Secret()) : system.By(0)));
		}
		App other;
		CHECK(other.Enter(system.door, system.By(1)) && other.HasList(SECOND) && NowUs() - began < 2 * SECOND); // (so long each may be silent)
		size_t stay = 0;
		for (auto& app: silent) {
			app->Hear(20 * MS);
			stay += app->lost ? 0 : 1;
		}
		CHECK(stay == 4);
		other.Leave();
	}
	own.Hear(20 * MS);
	CHECK(!own.closed && !own.lost && Until(3 * SECOND, [&] { return system.service.Status().apps == 1; }));
	App again; // when they are gone it may come as before
	Pause(2 * SECOND);
	CHECK(again.Enter(system.door, system.By(0), 2) && again.HasList());
}

// ---- What the socket for titles has to stand

void Rubbish() {
	System system(1);
	system.Run();
	const size_t     descriptors = Descriptors();
	std::minstd_rand random(99);
	App              app;
	CHECK(app.Enter(system.door) && app.HasList());
	{ // no Attach: nothing, something else, one without an id, and one that says nothing
		ByHand silent, other, none;
		CHECK(silent.socket.Connect(system.Socket(), silent.error));
		CHECK(other.socket.Connect(system.Socket(), other.error) && other.socket.Send(Bytes(300, 1)) && other.IsOver());
		CHECK(none.socket.Connect(system.Socket(), none.error) && none.Now({.step = RunStep::Running}) && none.IsOver());
		CHECK(silent.IsOver(3 * SECOND));
		std::vector<std::unique_ptr<ByHand>> many;
		for (int i = 0; i < 12; i++) { // more than have a place, and a right one after them
			CHECK(many.emplace_back(std::make_unique<ByHand>())->socket.Connect(system.Socket(), other.error));
		}
		ByHand right, second;
		CHECK(right.Attach(system.Socket()) && app.Sees(RunStep::Loading) && !second.Attach(system.Socket(), "MADE00009") && second.over);
	}
	CHECK(app.Ended(RunEnd::Crashed));
	for (int round = 0; round < 60; round++) { // each message, changed at some places, and descriptors that nobody asked for
		ByHand title;
		CHECK(title.Attach(system.Socket()));
		for (int i = 0; i < 100; i++) {
			std::array<uint8_t, 512> out;
			LibraryText              text = {'x'};
			const std::array         sizes = {
                std::function<size_t()>([&] { return WriteTitleNow({.step = RunStep::Running, .takes_app = true, .device = LocalKey {1}}, out); }),
                std::function<size_t()>([&] { return WriteTaken({.number = 1}, out); }),
                std::function<size_t()>([&] { return WriteLocalDevice(LocalKind::Left, {.key = {5}}, out); }),
                std::function<size_t()>([&] { return WriteEnding({.why = RunEnd::Quit, .text = text}, out); }),
                std::function<size_t()>([&] { return WriteAttach({.handed = 1, .title = IdOf("MADE00001")}, out); }),
                std::function<size_t()>([&] { return WriteWelcome({.run = 1}, out); }),
                std::function<size_t()>([&] { return WriteLeaving({.off = true}, out); })};
			const size_t size = sizes[random() % sizes.size()]();
			for (uint32_t n = random() % 4; n != 0; n--) {
				out[random() % size] = static_cast<uint8_t>(random());
			}
			if (!LocalSocket::Send(title.socket.Get(), std::span<const uint8_t>(out).first(size), i % 10 == 0 ? STDIN_FILENO : -1)) {
				break;
			}
		}
		title.socket.Close();
		CHECK(app.Until(3 * SECOND, [&] { return system.Step() == RunStep::Nothing; }));
	}
	CHECK(!app.closed && !app.lost);
	for (int i = 0; i < 300; i++) { // and what an app may say, over the library
		std::array<uint8_t, 512> out;
		size_t                   size = i % 3 == 0 ? WriteStartAsk({.number = 1, .title = IdOf("MADE00001")}, out) : i % 3 == 1 ? WriteCloseAsk({1, 2}, out) : WriteArtAsk({.number = 1, .title = IdOf("MADE00001")}, out);
		for (uint32_t n = random() % 5 + 1; n != 0; n--) {
			out[CONTROL_HEAD_BYTES + random() % (size - CONTROL_HEAD_BYTES)] = static_cast<uint8_t>(random());
		}
		app.Say(std::span<const uint8_t>(out).first(size));
		app.Hear(0);
	}
	app.Hear(200 * MS);
	CHECK(!app.closed && !app.lost);
	app.Leave();
	app.line.reset();
	CHECK(Until(3 * SECOND, [&] { return Descriptors() <= descriptors; }));
}

// It hangs: ten apps come one after the other. Each is cut after its time, not one stays, and when it says something again the next one is handed on.
void Hanging() {
	System system(1);
	system.Run();
	ByHand title;
	App    library;
	CHECK(title.Attach(system.Socket()) && title.Now({.step = RunStep::Running, .takes_app = true}) && library.Enter(system.door) && library.Until(SECOND, [&] { return library.now && library.now->takes_app; }));
	const size_t descriptors = Descriptors();
	{
		App            first;
		const uint64_t began = NowUs();
		CHECK(first.Greet(system.door) && title.Next(LocalKind::Handed)); // (each app has a thread of its own in the service: without this the second one may come before it)
		App second; // while the first is on its way
		CHECK(second.Greet(system.door) && second.Until(HANGS, [&] { return second.closed; }) && second.word.reason == CloseReason::Broken);
		CHECK(first.Until(HANGS, [&] { return first.lost; }) && NowUs() - began > 250 * MS);
		CHECK(library.Until(SECOND, [&] { return !library.now->takes_app; }));
	}
	for (int i = 0; i < 10; i++) {
		App app;
		CHECK(app.Greet(system.door) && app.Until(HANGS, [&] { return app.closed; }) && app.word.reason == CloseReason::Broken);
	}
	CHECK(!title.Next(LocalKind::Handed, 100 * MS)); // the first one, and no more
	title.with.Close();
	CHECK(Until(SECOND, [&] { return Descriptors() <= descriptors; }));
	// It is back. A Taken for one that is over changes nothing.
	std::array<uint8_t, 64> out;
	CHECK(title.Say(WriteTaken({.number = 1}, out), out) && library.Until(SECOND, [&] { return library.now->takes_app; }));
	App              app;
	ControlWay       way;
	HandOver::Caller caller;
	Error            error;
	CHECK(app.Greet(system.door) && title.Next(LocalKind::Handed) && HandOver::Take(std::span(title.in).first(title.size), title.with.Release(), way, caller, error) && caller.number == 2);
	CHECK(title.Say(WriteTaken({.number = caller.number}, out), out));
	Pause(500 * MS); // more than it had
	CHECK(way.Send(std::span<const uint8_t>(out).first(WriteClose({.reason = CloseReason::Left}, out)), error) && app.Until(SECOND, [&] { return app.closed; }) && app.word.reason == CloseReason::Left);
}

// ---- Who has the door

void PortIsTaken() {
	System    system(1);
	TcpSocket other;
	Error     error;
	CHECK(other.Listen(system.door, error));
	system.door.port = other.Local().port;
	CHECK(system.Begin());
	system.Pair();
	CHECK(!system.Listen() && system.error.Any());
	Title title(system.Socket());
	title.Shows(RunStep::Running);
	CHECK(title.service.Now() == TitleAtService::State::Attached && !title.service.HasDoor() && !system.service.Status().listens);
	CHECK(Until(SECOND, [&] { return system.service.Status().now.step == RunStep::Running; }) && !system.service.Status().now.takes_app); // nobody could come
	other.Close();
	CHECK(system.Listen() && title.IsAttached(SECOND));
	Viewer viewer(system.door, Secret());
	CHECK(viewer.Connected() && viewer.Moves());
	App app;
	CHECK(app.Enter(system.door) && app.HasList());
	// Other addresses: those who are there stay.
	CHECK(system.service.Listen({Address::Loopback(Family::V4, 0)}, system.pairing.get(), error) && viewer.Moves());
	app.Hear(300 * MS);
	CHECK(!app.lost && !app.closed && title.service.HasDoor());
}

void SecondService() {
	System system(1);
	system.Run();
	App         app;
	LinkService second;
	Error       error;
	CHECK(app.Enter(system.door) && app.HasList());
	CHECK(!second.Begin({.titles = &system.titles, .socket = system.Socket()}, error) && std::strcmp(error.Text(), "another program has the lock") == 0 && !second.Listen({system.door}, nullptr, error));
	Title title(system.Socket()); // the first one's socket is there as before
	CHECK(title.IsAttached(100 * MS) && app.Sees(RunStep::Loading));
	system.service.End(false);
	CHECK(!std::filesystem::exists(system.Socket()) && std::filesystem::exists(system.folder.path / "service.lock"));
	CHECK(second.Begin({.titles = &system.titles, .socket = system.Socket()}, error) && Until(3 * SECOND, [&] { return second.Status().now.step == RunStep::Loading; }));
}

// As the emulator does it for a title: it has the door while there is no service.
class WithDoor {
public:
	WithDoor(System& system, Title& title): m_system(system), m_title(title) {}
	void Step() {
		const auto state = m_title.service.Now();
		Error      error;
		if (state == TitleAtService::State::Alone && !open) {
			open = m_own.Take(m_system.folder.path, "System", m_system.screen, error) && m_title.host.Listen({m_system.door}, m_own.Pairing(), error);
			m_system.door.port = open ? m_title.host.Door(0).port : m_system.door.port;
		} else if (state == TitleAtService::State::Attached && m_own.Pairing() != nullptr) {
			m_title.host.Listen({}, nullptr, error);
			m_own.Leave();
			open = false;
		}
	}
	bool open = false;

	OwnFolder& Own() { return m_own; }

private:
	System&   m_system;
	Title&    m_title;
	OwnFolder m_own;
};

// The service comes and goes while a title runs and is seen: the picture goes on through all of it, and stops when it is switched off.
void OnAndOff() {
	System system(1, 1);
	Title  title(system.Socket());
	title.Shows(RunStep::Running);
	WithDoor door(system, title);
	door.Step();
	CHECK(door.open && title.service.Now() == TitleAtService::State::Alone);
	Viewer viewer(system.door, {system.devices[0], door.Own().Pairing()->Shown()});
	CHECK(viewer.Connected() && viewer.Moves() && Until(SECOND, [&] { return door.Own().Pairing()->Devices()[0].connected; }));
	const uint32_t connection = viewer.session.Status().connection;
	const auto     steady     = [&] { return viewer.Moves() && viewer.session.Status().connection == connection; };

	// It comes: first its socket, then, when the title has let go, the folder and the door.
	CHECK(system.Begin());
	OwnFolder own;
	Error     error;
	CHECK(!own.Take(system.folder.path, "System", system.screen, error));
	CHECK(Until(4 * SECOND, [&] { return door.Step(), title.service.Now() == TitleAtService::State::Attached; }) && steady());
	door.Step();
	CHECK(!door.open && !title.service.HasDoor() && own.Take(system.folder.path, "System", system.screen, error));
	CHECK(system.service.Listen({system.door}, own.Pairing(), error) && title.IsAttached(SECOND) && steady());
	App app;
	CHECK(app.Enter(system.door, {system.devices[0], own.Pairing()->Shown()}) && app.Sees(RunStep::Running) && !app.now->other_app && app.now->takes_app);
	const uint32_t run = app.now->run;

	// Gone for a moment, and back.
	system.service.End(false);
	own.Leave();
	CHECK(app.Until(SECOND, [&] { return app.lost || app.closed; }) && app.lost && Until(SECOND, [&] { return title.service.Now() == TitleAtService::State::Waits; }) && steady());
	CHECK(system.Begin() && own.Take(system.folder.path, "System", system.screen, error) && system.service.Listen({system.door}, own.Pairing(), error) && title.IsAttached(2 * SECOND) && steady());
	App again;
	CHECK(again.Enter(system.door, {system.devices[0], own.Pairing()->Shown()}) && again.Sees(RunStep::Running) && again.now->run >= run && !again.now->other_app);

	// Gone for good: after ten seconds the title has the door again.
	system.service.End(false);
	own.Leave();
	const uint64_t gone = NowUs();
	CHECK(Until(12 * SECOND, [&] { return door.Step(), door.open; }) && NowUs() - gone > 9 * SECOND && steady() && Until(SECOND, [&] { return door.Own().Pairing()->Devices()[0].connected; }));

	// And back, and switched off: the app goes and nobody comes in, until it is switched on again.
	CHECK(system.Begin() && Until(4 * SECOND, [&] { return door.Step(), title.service.Now() == TitleAtService::State::Attached; }));
	door.Step();
	CHECK(own.Take(system.folder.path, "System", system.screen, error) && system.service.Listen({system.door}, own.Pairing(), error) && title.IsAttached(SECOND) && steady());
	App last;
	CHECK(last.Enter(system.door, {system.devices[0], own.Pairing()->Shown()}) && last.Sees(RunStep::Running));
	std::thread ends([&] { system.service.End(true); });
	CHECK(last.Until(SECOND, [&] { return last.closed; }) && last.word.reason == CloseReason::Left && std::strcmp(last.word.text.data(), "Switched off") == 0);
	ends.join();
	own.Leave();
	CHECK(Until(2 * SECOND, [&] { return viewer.session.Status().problem == Problem::Ended; }) && title.service.Now() == TitleAtService::State::Off);
	door.Step();
	CHECK(!door.open);
	CHECK(system.Begin() && own.Take(system.folder.path, "System", system.screen, error) && system.service.Listen({system.door}, own.Pairing(), error) && title.IsAttached(4 * SECOND));
	Viewer back(system.door, {system.devices[0], own.Pairing()->Shown()});
	CHECK(back.Connected() && back.Moves());
	system.service.End(false); // before what it uses goes
}

uint16_t FreePort() {
	TcpSocket socket;
	Error     error;
	CHECK(socket.Listen(Address::Loopback(Family::V4, 0), error));
	return socket.Local().port;
}

// made_up_service with made_up_host as another process, each title doing what it should not. As an app sees it, and what is left of it.
void Programs() {
	Folder               folder;
	DeviceKey            device;
	KnownDevices         known;
	NoScreen             screen;
	Error                error;
	PublicKey            host;
	const Address        door = Address::Loopback(Family::V4, FreePort());
	const auto           beside = std::filesystem::read_symlink("/proc/self/exe").parent_path();
	std::array           words  = {(beside / "made_up_service").string(), std::string("--keys"), folder.path.string(), std::string("--each"), std::string("--at"), std::string(AddressText(door).data())};
	std::vector<char*>   pointers;
	pid_t                process = 0;
	CHECK(device.Make(error) && known.Add(device.Shown(), std::string_view("Device"), 1, error) && known.Store(folder.path / "devices", error));
	{
		HostPairing pairing; // which makes the host's key
		CHECK(pairing.Begin({.key = folder.path / "host-key", .devices = folder.path / "devices"}, "System", screen, error));
		host = pairing.Shown();
	}
	for (auto& word: words) {
		pointers.push_back(word.data());
	}
	pointers.push_back(nullptr);
	CHECK(posix_spawn(&process, words[0].c_str(), nullptr, nullptr, pointers.data(), environ) == 0);
	CHECK(Until(5 * SECOND, [&] { App tries; return tries.Connect(door, {device, host}); }));
	App app;
	CHECK(app.Enter(door, {device, host}) && app.HasList(6 * SECOND) && app.titles.size() == 12 && app.titles[7].files == TitleFiles::Away);
	const auto asks = [&](const char* id) {
		auto how = RunAnswer::NotYet;
		for (int i = 0; i < 50 && how == RunAnswer::NotYet; i++) { // the one before has just ended
			app.Hear(100 * MS);
			how = app.Start(id);
		}
		return how;
	};
	const auto starts = [&](const char* id) { return asks(id) == RunAnswer::Accepted; };
	CHECK(app.Start("MADE00008") == RunAnswer::NoFiles);
	CHECK(starts("MADE00002") && app.Sees(RunStep::Running, 6 * SECOND) && app.Ended(RunEnd::Crashed, 8 * SECOND));
	CHECK(starts("MADE00003") && app.Sees(RunStep::Running, 6 * SECOND) && app.Ended(RunEnd::OutOfMemory, 8 * SECOND));
	for (const char* id: {"MADE00004", "MADE00005"}) { // it hangs, or does not want to
		CHECK(starts(id) && app.Sees(RunStep::Running, 6 * SECOND));
		app.Hear(100 * MS);
		app.Until(id[8] == '4' ? 5 * SECOND : 0, [] { return false; }); // until it hangs
		CHECK(app.CloseTitle(app.now->run) == RunAnswer::Accepted && app.Sees(RunStep::Closing) && app.Sees(RunStep::NoAnswer, 12 * SECOND) && app.CloseTitle(app.now->run, true) == RunAnswer::Accepted &&
		      app.Ended(RunEnd::Stopped, 6 * SECOND));
	}
	CHECK(starts("MADE00006") && app.Sees(RunStep::Starting) && app.CloseTitle(app.now->run) == RunAnswer::Accepted && app.Sees(RunStep::NoAnswer, 12 * SECOND) &&
	      app.CloseTitle(app.now->run, true) == RunAnswer::Accepted && app.Ended(RunEnd::Stopped, 6 * SECOND));
	// Another one comes in its place: before the call that starts it has returned or after it, whichever process is quicker (docs/SERVICE.md; NoAnswer has the one and the other).
	const auto how = asks("MADE00007");
	CHECK(app.Sees(RunStep::Running, 6 * SECOND) && app.now->title == IdOf("OTHER00001") && (how == RunAnswer::Accepted ? app.now->last && app.now->last->why == RunEnd::NotStarted : how == RunAnswer::OtherRun && !app.now->last));
	// The one that waits, in place of this one; and it is seen, and closed.
	CHECK(app.Start("MADE00009", app.now->run) == RunAnswer::Accepted && app.Until(12 * SECOND, [&] { return app.now->step == RunStep::Running && app.now->title == IdOf("MADE00009"); }));
	{
		Viewer viewer(door, {device, host});
		CHECK(viewer.Connected());
		CHECK(app.Until(20 * SECOND, [&] { return viewer.pictures >= 5; })); // (without a graphics card some seconds pass until the first is coded)
		CHECK(!app.now->other_app);
		CHECK(app.CloseTitle(app.now->run) == RunAnswer::Accepted && app.Ended(RunEnd::Asked, 6 * SECOND) && Until(SECOND, [&] { return viewer.session.Status().problem == Problem::Ended; }));
	}
	kill(process, SIGTERM);
	int status = 1;
	waitpid(process, &status, 0);
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0 && !std::filesystem::exists(folder.path / "title"));
}

// "service_tests service FOLDER PORT": until it is killed.
int AsService(const char* folder, const char* port) {
	Titles      titles(folder, 3);
	LinkService service;
	Error       error;
	const bool  begun = service.Begin({.secret = Secret(), .titles = &titles, .socket = std::filesystem::path(folder) / "title"}, error);
	bool        open  = false;
	Until(20 * SECOND, [&] { return open = begun && service.Listen({Address::Loopback(Family::V4, static_cast<uint16_t>(std::strtoul(port, nullptr, 10)))}, nullptr, error); });
	std::printf("%s\n", open ? "open" : error.Text());
	std::fflush(stdout);
	Until(60 * SECOND, [] { return false; });
	return 0;
}

class Another {
public:
	explicit Another(const std::filesystem::path& folder, uint16_t port) {
		std::string        self = std::filesystem::read_symlink("/proc/self/exe").string(), word = "service", where = folder.string(), at = std::to_string(port);
		std::array<char*, 5> words = {self.data(), word.data(), where.data(), at.data(), nullptr};
		CHECK(posix_spawn(&m_process, self.c_str(), nullptr, nullptr, words.data(), environ) == 0);
	}
	~Another() { Kill(); }
	void Kill() {
		if (m_process != 0) {
			kill(m_process, SIGKILL);
			waitpid(m_process, nullptr, 0);
			m_process = 0;
		}
	}

private:
	pid_t m_process = 0;
};

void Killed() {
	Folder         folder;
	const Address  door = Address::Loopback(Family::V4, FreePort());
	auto           first = std::make_unique<Another>(folder.path, door.port);
	CHECK(Until(5 * SECOND, [&] { return std::filesystem::exists(folder.path / "title"); }));
	Title title(folder.path / "title");
	title.Shows(RunStep::Running);
	CHECK(title.IsAttached());
	App    app;
	Viewer viewer(door, Secret());
	CHECK(app.Enter(door) && app.Sees(RunStep::Running, 6 * SECOND) && viewer.Connected() && viewer.Moves());
	const uint32_t connection = viewer.session.Status().connection, run = app.now->run;
	first->Kill();
	CHECK(app.Until(SECOND, [&] { return app.lost; }) && Until(SECOND, [&] { return title.service.Now() == TitleAtService::State::Waits; }) && viewer.Moves());
	Pause(SECOND);
	const Another second(folder.path, door.port);
	CHECK(title.IsAttached() && viewer.Moves() && viewer.session.Status().connection == connection);
	App again;
	CHECK(Until(3 * SECOND, [&] { App tries; return tries.Connect(door, Secret()); }) && again.Enter(door) && again.Sees(RunStep::Running, 6 * SECOND) && again.now->run > run);
	title.End(Ending {.why = RunEnd::Quit});
	CHECK(again.Ended(RunEnd::Quit));
}

// ---- Often

void Often() {
	System system(3);
	system.Run();
	App app;
	CHECK(app.Enter(system.door) && app.HasList());
	const auto round = [&](int i) {
		CHECK(app.Start("MADE00001") == RunAnswer::Accepted);
		Title title(system.Socket());
		title.Shows(RunStep::Running);
		CHECK(app.Sees(RunStep::Running) && app.Until(SECOND, [&] { return app.now->takes_app; }));
		{
			App seen; // up to its end by the title
			CHECK(seen.Greet(system.door));
			seen.Hear(i % 2 == 0 ? 0 : 50 * MS);
		}
		CHECK(app.CloseTitle(app.now->run) == RunAnswer::Accepted && Until(SECOND, [&] { return title.asked == 1; }));
		title.End(Ending {.why = RunEnd::Quit});
		CHECK(app.Ended(RunEnd::Asked) && app.Sees(RunStep::Nothing));
		app.replies.clear();
		system.titles.With([&] { system.titles.log.clear(); });
	};
	for (int i = 0; i < 5; i++) {
		round(i);
	}
	const size_t before = InUse(), descriptors = Descriptors();
	for (int i = 0; i < 50; i++) {
		round(i);
	}
	const size_t after = InUse();
	std::printf("50 times start and end: %zd bytes more in use, %zd descriptors\n", static_cast<ssize_t>(after) - static_cast<ssize_t>(before), static_cast<ssize_t>(Descriptors()) - static_cast<ssize_t>(descriptors));
	CHECK(after < before + 20000 && Until(SECOND, [&] { return Descriptors() == descriptors; }));
}

} // namespace

int main(int argc, char** argv) {
	if (argc == 4 && std::strcmp(argv[1], "service") == 0) {
		return AsService(argv[2], argv[3]);
	}
	SomeOfThem some(argc, argv);
	Error      error;
	CHECK(CryptoReady(error));
	const auto run = [&](const char* name, auto test) {
		if (some.Next(name)) {
			const uint64_t before = NowUs();
			test();
			std::printf("%s: %.1f s\n", name, static_cast<double>(NowUs() - before) / 1e6);
			std::fflush(stdout);
		}
	};
	run("handing", Handing);
	run("wrong packets", WrongPackets);
#if !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__) // these have copies of their own of what is in the memory, and more of it than can be looked through
	run("no keys", NoKeysLeft);
#endif
	run("first words", FirstWords);
	run("first seconds", FirstSeconds);
	run("start and close", StartAndClose);
	run("gives way", GivesWay);
	run("screen rights", ScreenRights);
	run("fail", StartsThatFail);
	run("no answer", NoAnswer);
	run("alone", RunsAlone);
	run("rights", Rights);
	run("left", LeftAtTitle);
	run("list", ListChanges);
	run("pictures", Pictures);
	run("slow pictures", SlowPictures);
	run("bounds", Bounds);
	run("crowd", Crowd);
	run("rubbish", Rubbish);
	run("hanging", Hanging);
	run("port", PortIsTaken);
	run("second", SecondService);
	run("on and off", OnAndOff);
	run("killed", Killed);
	run("often", Often);
	run("programs", Programs);
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed.load());
	return g_failed == 0 ? 0 : 1;
}
