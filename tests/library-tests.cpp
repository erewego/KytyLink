// The app's end of the library, against a host that the test writes itself: so it can also say what no right one would.
#include "session/appLibrary.h"

#include "session/line.h"
#include "transport/codeExchange.h"
#include "transport/devices.h"
#include "transport/door.h"
#include "transport/sleeper.h"

#include "pads-check.h"
#include "some-of-them.h"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_surface.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

using namespace KytyLink;

namespace {

namespace fs = std::filesystem;

constexpr uint64_t SECOND_US = 1000000;

TitleId Id(const std::string& text) {
	TitleId id = {};
	std::copy_n(text.begin(), std::min(text.size(), id.size() - 1), id.begin());
	return id;
}

LibraryText Words(const std::string& text) {
	LibraryText words = {};
	std::copy_n(text.begin(), std::min(text.size(), words.size() - 1), words.begin());
	return words;
}

bool Until(const std::function<bool()>& is_so, uint64_t most_us = 10 * SECOND_US) {
	Sleeper sleeper;
	for (const uint64_t end = NowUs() + most_us; !is_so();) {
		if (NowUs() > end) {
			return false;
		}
		sleeper.Until(NowUs() + 2000);
	}
	return true;
}

void For(uint64_t us) {
	Until([] { return false; }, us);
}

// Another picture for each number.
std::vector<uint8_t> Png(int width, int height, uint64_t number, SDL_PixelFormat format = SDL_PIXELFORMAT_RGBA32) {
	std::vector<uint8_t> rgba(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
	for (size_t i = 0; i < rgba.size(); i++) {
		rgba[i] = i % 4 == 3 ? 255 : static_cast<uint8_t>((i / 4 % 251) * (number % 13 + 1) + number);
	}
	SDL_Surface*         plain = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, rgba.data(), width * 4);
	SDL_Surface*         other = SDL_ConvertSurface(plain, format);
	SDL_IOStream*        to    = SDL_IOFromDynamicMem();
	std::vector<uint8_t> png;
	CHECK(plain != nullptr && other != nullptr && to != nullptr && SDL_SavePNG_IO(other, to, false));
	png.resize(static_cast<size_t>(SDL_GetIOSize(to)));
	SDL_SeekIO(to, 0, SDL_IO_SEEK_SET);
	CHECK(SDL_ReadIO(to, png.data(), png.size()) == png.size());
	SDL_CloseIO(to);
	SDL_DestroySurface(other);
	SDL_DestroySurface(plain);
	return png;
}

class Folder {
public:
	Folder(): path(fs::temp_directory_path() / ("kytylink-library-" + std::to_string(NowUs()) + "-" + std::to_string(s_count++))) { fs::create_directories(path); }
	~Folder() {
		std::error_code ignored;
		fs::remove_all(path, ignored);
	}
	Folder(const Folder&)            = delete;
	Folder& operator=(const Folder&) = delete;

	[[nodiscard]] size_t Files() const {
		size_t files = 0;
		for (const auto& e: fs::recursive_directory_iterator(path)) {
			files += e.is_regular_file() ? 1 : 0;
		}
		return files;
	}

	const fs::path path;

private:
	static inline std::atomic<int> s_count = 0;
};

// The lasting keys of both ends.
struct Keys {
	DeviceKey host;
	DeviceKey app;

	Keys() {
		Error error;
		CHECK(host.Make(error) && app.Make(error));
	}
	[[nodiscard]] Introduction OfApp() const { return {app, host.Shown()}; }
};

// A host, in a thread of its own. It has one connection at a time.
class Host {
public:
	enum class Does : uint8_t { Serves, SaysNothing, Closes, Cuts };

	explicit Host(const Keys& keys): m_own(keys.host) {
		Error error;
		CHECK(m_devices.Add(keys.app.Shown(), std::array {'A'}, 1, error));
		Begin({.own = &m_own, .devices = &m_devices});
	}
	explicit Host(const SessionSecret& secret): m_secret(secret) { Begin({.secret = &m_secret}); }
	~Host() {
		m_over = true;
		m_thread.join();
	}
	Host(const Host&)            = delete;
	Host& operator=(const Host&) = delete;

	[[nodiscard]] Address At() const { return m_door.Local(); }

	// The connection's thread does it next.
	void Do(std::function<void(Line&)> what) {
		const std::lock_guard lock(mutex);
		m_todo.push_back(std::move(what));
	}
	void Say(const SystemNow& next) {
		{
			const std::lock_guard lock(mutex);
			now = next;
		}
		Do([next](Line& line) { SayTo(line, [&](auto out) { return WriteSystemNow(next, out); }); });
	}
	void SayList(uint32_t number, std::vector<TitleFacts> next) {
		{
			const std::lock_guard lock(mutex);
			list   = number;
			titles = std::move(next);
		}
		Do([this](Line& line) { SayTitles(line); });
	}
	void Close(CloseReason reason, const char* text = "") {
		Do([this, reason, text](Line& line) {
			line.Finish(Closing(reason, text));
			m_ends = true;
		});
	}
	template <typename Write>
	static void SayTo(Line& line, Write write) {
		std::array<uint8_t, MAX_CONTROL> out;
		const size_t                     size = write(std::span<uint8_t>(out));
		CHECK(size != 0);
		line.Say(std::span<const uint8_t>(out).first(size));
	}
	void SayTitles(Line& line) {
		std::vector<TitleFacts> all;
		uint32_t                number = 0;
		{
			const std::lock_guard lock(mutex);
			all    = titles;
			number = list;
		}
		SayTo(line, [&](auto out) { return WriteLibraryHead({number, static_cast<uint32_t>(all.size())}, out); });
		for (auto& t: all) {
			t.list = number;
			SayTo(line, [&](auto out) { return WriteTitleFacts(t, out); });
		}
	}
	static void SayArt(Line& line, const ArtHead& head, std::span<const uint8_t> bytes) {
		SayTo(line, [&](auto out) { return WriteArtHead(head, out); });
		for (size_t at = 0; at < bytes.size(); at += ART_PIECE_BYTES) {
			SayTo(line, [&](auto out) { return WriteArtPiece({head.number, static_cast<uint32_t>(at), bytes.subspan(at, std::min(ART_PIECE_BYTES, bytes.size() - at))}, out); });
		}
	}

	std::mutex              mutex; // for these
	SystemNow               now    = {.may_start = true};
	uint32_t                list   = 1;
	std::vector<TitleFacts> titles;
	std::vector<StartAsk>   starts;
	std::vector<CloseAsk>   closes;
	std::vector<ArtAsk>     arts;      // all that came
	std::vector<Enter>      enters;
	Does                    does = Does::Serves;
	KytyLink::Close         word;
	RunAnswer               answer = RunAnswer::Accepted;
	bool                    holds  = false; // the answers to ArtAsk
	std::function<void(Line&, const ArtAsk&)> art; // in place of a right picture
	std::atomic<uint32_t>   connections {0};

	template <typename Look>
	auto With(Look look) {
		const std::lock_guard lock(mutex);
		return look();
	}

private:
	void Begin(const Admits& admits) {
		Error error;
		CHECK(m_door.Open(Address::Loopback(Family::V4, 0), admits, m_answered, error));
		m_thread = std::thread([this] { Run(); });
	}

	void Run() {
		while (!m_over) {
			const auto line = std::make_unique<Line>();
			Address    from;
			Error      error;
			if (m_door.Next(NowUs() + 5000, line->Way(), from, error) == Door::Got::App) {
				connections++;
				line->Begin();
				Serve(*line);
			}
		}
	}

	void Serve(Line& line) {
		std::span<const uint8_t> message;
		Enter                    enter;
		m_ends = false;
		CHECK(line.Hear(NowUs() + 2 * SECOND_US, message) != Line::Got::Message || ReadEnter(message, enter)); // the first one is that, or it went at once
		const Does what = With([&] {
			enters.push_back(enter);
			m_todo.clear();
			return does;
		});
		if (what == Does::Cuts) {
			return;
		}
		if (what == Does::Closes) {
			line.Finish(With([&] { return word; }));
			return;
		}
		if (what == Does::Serves) {
			const SystemNow first = With([&] { return now; });
			SayTo(line, [&](auto out) { return WriteSystemNow(first, out); });
			SayTitles(line);
		}
		std::deque<ArtAsk> waiting;
		while (!m_over && !m_ends) {
			const auto got = line.Hear(NowUs() + 2000, message);
			if (got == Line::Got::Closed || got == Line::Got::Lost) {
				line.Finish({});
				return;
			}
			StartAsk start;
			CloseAsk close;
			ArtAsk   ask;
			if (got == Line::Got::Message && ReadStartAsk(message, start)) {
				const auto reply = With([&] {
					starts.push_back(start);
					return answer;
				});
				SayTo(line, [&](auto out) { return WriteRunReply({start.number, reply, Words(reply == RunAnswer::Failed ? "Because" : "")}, out); });
			} else if (got == Line::Got::Message && ReadCloseAsk(message, close)) {
				const auto reply = With([&] {
					closes.push_back(close);
					return answer;
				});
				SayTo(line, [&](auto out) { return WriteRunReply({close.number, reply, {}}, out); });
			} else if (got == Line::Got::Message && ReadArtAsk(message, ask)) {
				With([&] { arts.push_back(ask); });
				waiting.push_back(ask);
			}
			while (!waiting.empty() && !With([&] { return holds; })) {
				Answer(line, waiting.front());
				waiting.pop_front();
			}
			std::vector<std::function<void(Line&)>> todo;
			With([&] { todo.swap(m_todo); });
			for (const auto& t: todo) {
				t(line);
			}
		}
	}

	void Answer(Line& line, const ArtAsk& ask) {
		uint64_t   stamp = 0;
		const auto other = With([&] {
			const auto at = std::ranges::find(titles, ask.title, &TitleFacts::id);
			stamp         = at != titles.end() ? at->art[static_cast<size_t>(ask.kind) - 1] : 0;
			return art;
		});
		if (other) {
			other(line, ask);
			return;
		}
		const auto most = MostOf(ask.kind, ask.size);
		const auto png  = Png(static_cast<int>(most.width), static_cast<int>(most.height), stamp);
		SayArt(line, {.number = ask.number, .coding = ArtCoding::Png, .width = most.width, .height = most.height, .bytes = static_cast<uint32_t>(png.size()), .stamp = stamp}, png);
	}

	DeviceKey                               m_own;
	KnownDevices                            m_devices;
	SessionSecret                           m_secret;
	FirstMessages                           m_answered;
	Door                                    m_door;
	std::atomic<bool>                       m_over {false};
	bool                                    m_ends = false;
	std::vector<std::function<void(Line&)>> m_todo;
	std::thread                             m_thread;
};

std::vector<TitleFacts> Titles(size_t count, uint64_t stamp = 100) {
	std::vector<TitleFacts> titles(count);
	for (size_t i = 0; i < count; i++) {
		titles[i] = {.list = 1, .id = Id("MADE" + std::to_string(10000 + i)), .name = Words("Made-up " + std::to_string(i)), .last_played_s = i, .vr = i % 2 == 0, .art = {stamp + i, stamp + 1000 + i, stamp + 2000 + i}};
	}
	return titles;
}

bool IsConnected(AppLibrary& library) {
	return library.Status().link == LinkStep::Connected;
}

bool HasList(AppLibrary& library, size_t titles) {
	return library.Status().titles != 0 && library.Titles().size() == titles;
}

// As the pages do it, in each frame until it is there.
bool Get(AppLibrary& library, const TitleId& title, ArtKind kind, int width, TitlePicture& picture, uint64_t most_us = 5 * SECOND_US) {
	return Until([&] {
		library.Status();
		return library.Picture(title, kind, width, width, picture);
	}, most_us);
}

bool Never(AppLibrary& library, const TitleId& title, ArtKind kind, uint64_t us = 300000) {
	TitlePicture picture;
	return !Get(library, title, kind, 256, picture, us);
}

// ---- The tests

void AList() {
	const Keys keys;
	Host       host(keys);
	host.titles = Titles(3);
	AppLibrary library;
	CHECK(library.Status().service == ServiceIs::NotKnown && library.Status().link == LinkStep::None && !library.Start(Id("MADE10000"), PlayOn::AsSet, 0));
	library.Connect(host.At(), keys.OfApp(), {});
	CHECK(library.Status().link == LinkStep::Connecting && Until([&] { return HasList(library, 3); }));
	CHECK(library.Status().service == ServiceIs::There && library.Status().now.may_start && library.Status().problem == Problem::None);
	CHECK(library.Titles()[2].id == Id("MADE10002") && std::string(library.Titles()[2].name.data()) == "Made-up 2" && library.Titles()[2].vr);

	// One title of the list changes, one is new; one of a list that nobody knows is nothing.
	const uint32_t first   = library.Status().titles;
	TitleFacts     changed = Titles(3)[1];
	changed.files          = TitleFiles::Away;
	TitleFacts added       = Titles(4)[3];
	TitleFacts stray       = Titles(5)[4];
	stray.list             = 7;
	host.Do([=](Line& line) {
		for (const auto& t: {stray, changed, added}) {
			Host::SayTo(line, [&](auto out) { return WriteTitleFacts(t, out); });
		}
	});
	CHECK(Until([&] { return HasList(library, 4); }) && library.Titles()[1].files == TitleFiles::Away && library.Titles()[3].id == Id("MADE10003") && library.Status().titles != first);

	// The next list counts when it is whole. Until then the one before does.
	const uint32_t before = library.Status().titles;
	host.Do([](Line& line) {
		auto next = Titles(2, 500);
		Host::SayTo(line, [&](auto out) { return WriteLibraryHead({2, 2}, out); });
		next[0].list = 2;
		Host::SayTo(line, [&](auto out) { return WriteTitleFacts(next[0], out); });
	});
	For(100000);
	CHECK(HasList(library, 4) && library.Status().titles == before);
	host.Do([](Line& line) {
		auto next    = Titles(2, 500);
		next[1].list = 2;
		Host::SayTo(line, [&](auto out) { return WriteTitleFacts(next[1], out); });
	});
	CHECK(Until([&] { return HasList(library, 2); }) && library.Titles()[1].art[0] == 501);
	host.SayList(3, {});
	CHECK(Until([&] { return HasList(library, 0); }));

	// What goes on.
	host.Say({.step = RunStep::Loading, .run = 5, .title = Id("MADE10001"), .name = Words("One"), .takes_app = true});
	CHECK(Until([&] { return library.Status().now.run == 5; }) && library.Status().now.takes_app && !library.Status().now.may_start);
	host.Do([](Line& line) { // a kind from a later build
		std::array<uint8_t, 64> out;
		line.Say(std::span<const uint8_t>(out).first(WriteControl(static_cast<ControlKind>(70), out, [](ByteWriter& w) { w.U32(1); })));
	});
	For(100000);
	CHECK(IsConnected(library) && host.connections == 1);
	library.Disconnect();
	CHECK(library.Status().link == LinkStep::None && library.Status().service == ServiceIs::NotKnown && library.Titles().empty());
}

void WithoutAService() {
	const Keys keys;
	struct Case {
		CloseReason reason;
		ServiceIs   service;
		Problem     problem;
	};
	for (const auto& c: {Case {CloseReason::Broken, ServiceIs::Missing, Problem::None}, Case {CloseReason::Other, ServiceIs::Missing, Problem::None}, Case {CloseReason::TitleEnded, ServiceIs::Missing, Problem::None},
	                     Case {CloseReason::Left, ServiceIs::Missing, Problem::None}, Case {CloseReason::Busy, ServiceIs::NotKnown, Problem::Busy}, Case {CloseReason::NoRoom, ServiceIs::NotKnown, Problem::NoMemory},
	                     Case {CloseReason::Unpaired, ServiceIs::NotKnown, Problem::Unpaired}}) {
		Host host(keys);
		host.With([&] {
			host.does = Host::Does::Closes;
			host.word = Closing(c.reason, "No greeting");
		});
		AppLibrary library;
		library.Connect(host.At(), keys.OfApp(), {});
		CHECK(Until([&] { return library.Status().link == LinkStep::None; }) && library.Status().service == c.service && library.Status().problem == c.problem);
		For(300000);
		CHECK(host.connections == 1); // once is enough
	}
	// One who does not know this device hangs up, and one who is not there is looked for some seconds.
	const Keys others;
	Host       host(others);
	AppLibrary strange;
	AppLibrary nobody;
	Address    nowhere = Address::Loopback(Family::V4, 1);
	strange.Connect(host.At(), keys.OfApp(), {});
	nobody.Connect(nowhere, keys.OfApp(), {});
	CHECK(Until([&] { return strange.Status().link == LinkStep::None; }, 3 * SECOND_US) && strange.Status().problem == Problem::OtherKey && strange.Status().service == ServiceIs::NotKnown);
	CHECK(nobody.Status().link == LinkStep::Connecting && Until([&] { return nobody.Status().link == LinkStep::None; }) && nobody.Status().problem == Problem::NotFound);
	// One that takes it and says nothing is not a host without a service.
	Host       silent(keys);
	AppLibrary waits;
	silent.With([&] { silent.does = Host::Does::SaysNothing; });
	waits.Connect(silent.At(), keys.OfApp(), {});
	CHECK(Until([&] { return waits.Status().link == LinkStep::None; }) && waits.Status().problem == Problem::NotFound && waits.Status().service == ServiceIs::NotKnown);
}

void StartAndClose() {
	const Keys keys;
	Host       host(keys);
	host.titles = Titles(3);
	AppLibrary library;
	library.Connect(host.At(), keys.OfApp(), {});
	CHECK(Until([&] { return HasList(library, 3); }));
	CHECK(library.Start(Id("MADE10001"), PlayOn::InHeadset, 7) && !library.Status().reply);
	CHECK(Until([&] { return library.Status().reply.has_value(); }) && library.Status().reply->what == RunAnswer::Accepted);
	host.With([&] { CHECK(host.starts.size() == 1 && host.starts[0] == (StartAsk {.number = library.Status().reply->number, .title = Id("MADE10001"), .on = PlayOn::InHeadset, .ends = 7})); });
	host.With([&] { host.answer = RunAnswer::Failed; });
	CHECK(library.CloseTitle(9, true) && !library.Status().reply); // the answer before is not this one's
	CHECK(Until([&] { return library.Status().reply.has_value(); }) && library.Status().reply->what == RunAnswer::Failed);
	host.With([&] { CHECK(host.closes.size() == 1 && host.closes[0].run == 9 && host.closes[0].outside && host.closes[0].number == host.starts[0].number + 1); });
	host.Do([](Line& line) { Host::SayTo(line, [&](auto out) { return WriteRunReply({1, RunAnswer::NotYet, {}}, out); }); }); // to one that is long over
	For(100000);
	CHECK(library.Status().reply->what == RunAnswer::Failed);
	CHECK(!library.Start({}, PlayOn::AsSet, 0) && !library.Start(Id("-x"), PlayOn::AsSet, 0) && !library.CloseTitle(0, false));
}

void LostAndBack() {
	const Keys keys;
	Host       host(keys);
	host.titles = Titles(3);
	host.now    = {.step = RunStep::Running, .run = 5, .title = Id("MADE10001"), .takes_app = true, .may_start = true};
	AppLibrary library;
	library.Connect(host.At(), keys.OfApp(), {});
	CHECK(Until([&] { return HasList(library, 3); }));
	for (const auto reason: {CloseReason::Broken, CloseReason::Other}) { // the service was started anew
		const uint32_t before = host.connections;
		host.Close(reason);
		CHECK(Until([&] { return library.Status().link == LinkStep::Connecting; }) && library.Status().now.run == 5 && library.Status().titles != 0 && library.Titles().size() == 3 && library.Status().service == ServiceIs::There);
		CHECK(!library.Start(Id("MADE10001"), PlayOn::AsSet, 5));
		CHECK(Until([&] { return IsConnected(library); }) && host.connections == before + 1);
	}
	host.With([&] { CHECK(host.enters.size() == 3 && host.enters[0] == host.enters[2]); }); // the same app
	// Meanwhile a title has the door, which knows of no library. That is no reason to give up.
	host.With([&] {
		host.does = Host::Does::Closes;
		host.word = Closing(CloseReason::Broken, "No greeting");
	});
	host.Close(CloseReason::Broken);
	const uint32_t before = host.connections;
	CHECK(Until([&] { return host.connections >= before + 3; }) && library.Status().link == LinkStep::Connecting && library.Status().service == ServiceIs::There);
	host.With([&] { host.does = Host::Does::Serves; });
	CHECK(Until([&] { return IsConnected(library); }));
	// It says itself that this is the end.
	host.Close(CloseReason::Left, "Switched off");
	CHECK(Until([&] { return library.Status().link == LinkStep::None; }) && library.Status().problem == Problem::Lost && std::string(library.Status().note.data()) == "Switched off");
	const uint32_t after = host.connections;
	For(500000);
	CHECK(host.connections == after);
	library.Connect(host.At(), keys.OfApp(), {});
	CHECK(Until([&] { return IsConnected(library); }));
	host.Close(CloseReason::Unpaired);
	CHECK(Until([&] { return library.Status().link == LinkStep::None; }) && library.Status().problem == Problem::Unpaired);
}

// Half a minute, and for as long as a title is seen.
void HowLongItIsLookedFor() {
	const Keys                          keys;
	std::array<AppLibrary, 2>           libraries;
	std::array<std::unique_ptr<Host>, 2> hosts;
	for (size_t i = 0; i < 2; i++) {
		hosts[i] = std::make_unique<Host>(keys);
		libraries[i].Connect(hosts[i]->At(), keys.OfApp(), {});
		CHECK(Until([&] { return IsConnected(libraries[i]); }));
	}
	libraries[1].Stay(true);
	hosts = {};
	const uint64_t gone = NowUs();
	CHECK(Until([&] { return libraries[0].Status().link == LinkStep::None; }, 36 * SECOND_US) && libraries[0].Status().problem == Problem::Lost && NowUs() - gone > 25 * SECOND_US);
	For(2 * SECOND_US);
	CHECK(libraries[1].Status().link == LinkStep::Connecting && libraries[1].Status().problem == Problem::None);
	libraries[1].Stay(false);
	CHECK(Until([&] { return libraries[1].Status().link == LinkStep::None; }, 2 * SECOND_US) && libraries[1].Status().problem == Problem::Lost);
}

void Pictures() {
	const Keys   keys;
	const Folder folder;
	TitlePicture picture;
	const auto   first = [] { return Id("MADE10000"); };
	{
		Host host(keys);
		host.titles          = Titles(4);
		host.titles[3].art   = {0, 1003, 0}; // no icon
		AppLibrary library;
		library.Connect(host.At(), keys.OfApp(), folder.path);
		CHECK(Until([&] { return HasList(library, 4); }));
		CHECK(Get(library, first(), ArtKind::Icon, 200, picture) && picture.width == 256 && picture.height == 256);
		TitlePicture right;
		CHECK(UnpackPng(Png(256, 256, 100), {256, 256}, {}, right) && picture.rgba == right.rgba && !right.rgba.empty());
		CHECK(Get(library, first(), ArtKind::Icon, 300, picture) && picture.width == 512);
		CHECK(Get(library, first(), ArtKind::Background, 1280, picture) && picture.width == 1920); // (1280 high is more than the small one has)
		CHECK(Until([&] { library.Status(); return library.Picture(first(), ArtKind::Background, 1280, 720, picture); }) && picture.width == 1280 && picture.height == 720);
		CHECK(Get(library, first(), ArtKind::Logo, 1920, picture) && picture.width == 1920);
		CHECK(library.Asked() == 5 && folder.Files() == 5);
		// This host does not know the picture of the start, and is not asked for it.
		CHECK(library.Titles()[0].art[3] == 0 && Never(library, first(), ArtKind::Start) && library.Asked() == 5);
		CHECK(Get(library, first(), ArtKind::Icon, 200, picture) && library.Asked() == 5); // from the disk
		CHECK(Never(library, Id("MADE10003"), ArtKind::Icon) && Never(library, Id("NOBODY"), ArtKind::Icon) && library.Asked() == 5);
		// Its picture is another one now: the old file goes.
		auto next   = Titles(4);
		next[0].art = {9999, 1100, 2100};
		host.SayList(2, next);
		CHECK(Until([&] { return library.Status().titles != 0 && library.Titles()[0].art[0] == 9999; }));
		CHECK(Get(library, first(), ArtKind::Icon, 200, picture) && UnpackPng(Png(256, 256, 9999), {256, 256}, {}, right) && picture.rgba == right.rgba && library.Asked() == 6 && folder.Files() == 5);
	}
	{ // One that knows it, and has it for one of the two. It is kept as the others are.
		const Folder of_its_own;
		Host         host(keys);
		host.titles        = Titles(2);
		host.titles[0].art = {100, 1100, 2100, 3100};
		AppLibrary library;
		library.Connect(host.At(), keys.OfApp(), of_its_own.path);
		CHECK(Until([&] { return HasList(library, 2); }));
		CHECK(Get(library, first(), ArtKind::Start, 1920, picture) && picture.width == 1920 && Get(library, first(), ArtKind::Start, 1920, picture) && library.Asked() == 1 && of_its_own.Files() == 1);
		CHECK(Never(library, Id("MADE10001"), ArtKind::Start) && library.Asked() == 1);
	}
	// The next start of the app, and the system has another address.
	{
		Host host(keys);
		host.titles        = Titles(4);
		host.titles[0].art = {9999, 1100, 2100};
		AppLibrary library;
		library.Connect(host.At(), keys.OfApp(), folder.path);
		CHECK(Until([&] { return HasList(library, 4); }));
		CHECK(Get(library, first(), ArtKind::Icon, 200, picture) && Get(library, first(), ArtKind::Icon, 512, picture) == true);
		CHECK(Get(library, first(), ArtKind::Background, 1920, picture) && Get(library, first(), ArtKind::Logo, 1920, picture));
		CHECK(library.Asked() == 1); // the large icon, whose picture is another one
		// A file that somebody has broken comes anew.
		const fs::path of = KeptArt::FolderOf(folder.path, keys.host.Shown());
		CHECK(of.filename().string() == MarkOf(keys.host.Shown()).data());
		std::ofstream(of / FileOf({Id("MADE10000"), ArtKind::Icon, ArtSize::Small, 9999}), std::ios::trunc) << "x";
		CHECK(Get(library, first(), ArtKind::Icon, 200, picture) && library.Asked() == 2);
		// Unpaired: nothing stays.
		library.Disconnect();
		library.Forget(folder.path, keys.host.Shown());
	}
	CHECK(folder.Files() == 0);
	// By a secret nothing is kept.
	SessionSecret           secret;
	Error                   error;
	std::array<uint8_t, 32> bytes;
	bytes.fill(7);
	CHECK(secret.Set(bytes, error));
	Host host(secret);
	host.titles = Titles(1);
	AppLibrary library;
	library.Connect(host.At(), secret, folder.path);
	CHECK(Until([&] { return HasList(library, 1); }) && Get(library, first(), ArtKind::Icon, 200, picture) && folder.Files() == 0);
}

void PicturesThatDoNotCome() {
	const Keys   keys;
	const Folder folder;
	Host         host(keys);
	host.titles = Titles(6);
	host.now    = {.step = RunStep::Running, .run = 5, .title = Id("MADE10005")};
	host.art    = [&](Line& line, const ArtAsk& ask) {
		const std::string title = ask.title.data();
		const auto        good  = Png(256, 256, 1);
		ArtHead           head  = {.number = ask.number, .coding = ArtCoding::Png, .width = 256, .height = 256, .bytes = static_cast<uint32_t>(good.size()), .stamp = 1};
		if (title == "MADE10000" || title == "MADE10001") {
			head = {.number = ask.number, .lack = title == "MADE10000" ? ArtLack::NoArt : ArtLack::ArtLater};
			Host::SayArt(line, head, {});
		} else if (title == "MADE10002") { // larger than it was asked for
			const auto large = Png(300, 256, 1);
			head.width       = 300;
			head.bytes       = static_cast<uint32_t>(large.size());
			Host::SayArt(line, head, large);
		} else if (title == "MADE10003") { // another size than it says
			head.width = 200;
			Host::SayArt(line, head, good);
		} else if (title == "MADE10004") { // cut off, in the middle of what is packed
			head.bytes = 200;
			Host::SayArt(line, head, std::span(good).first(200));
		} else {
			head.coding = ArtCoding::Jpeg;
			Host::SayArt(line, head, std::vector<uint8_t>(head.bytes, 3));
		}
	};
	AppLibrary library;
	library.Connect(host.At(), keys.OfApp(), folder.path);
	CHECK(Until([&] { return HasList(library, 6); }));
	const auto ask_all = [&](uint64_t us) {
		TitlePicture picture;
		bool         any = false;
		Until([&] {
			library.Status();
			for (const auto& t: library.Titles()) {
				any = library.Picture(t.id, ArtKind::Icon, 100, 100, picture) || any;
			}
			return false;
		}, us);
		return any;
	};
	CHECK(!ask_all(SECOND_US) && library.Asked() == 6 && IsConnected(library) && folder.Files() == 0); // each once
	// A title has ended: now there may be memory for the one that was to come later.
	host.Say({.last = SystemNow::Last {.run = 5, .why = RunEnd::Quit}});
	CHECK(!ask_all(SECOND_US) && library.Asked() == 7);
	host.With([&] { CHECK(host.arts.back().title == Id("MADE10001")); });
	// And on the next connection.
	host.Close(CloseReason::Broken);
	CHECK(Until([&] { return !IsConnected(library); }) && Until([&] { return IsConnected(library); }));
	CHECK(!ask_all(SECOND_US) && library.Asked() == 8);
}

// The title that the player looks at goes before the others, and what nobody wants to see any more is not asked for.
void WhoseTurnItIs() {
	const Keys keys;
	Host       host(keys);
	host.titles = Titles(60);
	host.holds  = true;
	AppLibrary library;
	library.Connect(host.At(), keys.OfApp(), {});
	CHECK(Until([&] { return HasList(library, 60); }));
	const auto frames = [&](size_t from, size_t to, const char* focus, uint64_t us) {
		size_t       came = 0;
		TitlePicture picture;
		Until([&] {
			library.Status();
			for (size_t i = from; i < to; i++) {
				came += library.Picture(Id("MADE" + std::to_string(10000 + i)), ArtKind::Icon, 100, 100, picture) ? 1 : 0;
			}
			if (focus != nullptr) {
				came += library.Picture(Id(focus), ArtKind::Background, 1280, 720, picture) ? 1 : 0;
			}
			return false;
		}, us);
		return came;
	};
	CHECK(frames(0, 20, nullptr, 300000) == 0);
	host.With([&] { CHECK(host.arts.size() == AppLibrary::MOST_ON_WAY && host.arts[0].title == Id("MADE10000") && host.arts[3].title == Id("MADE10003")); });
	CHECK(frames(0, 20, "MADE10015", 100000) == 0);
	CHECK(frames(40, 60, "MADE10015", 400000) == 0); // the page has moved on
	host.With([&] { host.holds = false; });
	CHECK(frames(40, 60, "MADE10015", 3 * SECOND_US) >= 21);
	host.With([&] {
		CHECK(host.arts[4].title == Id("MADE10015") && host.arts[4].kind == ArtKind::Background);
		CHECK(std::ranges::none_of(host.arts, [](const ArtAsk& a) { return a.title == Id("MADE10010"); }));
	});
}

// What no right host says: the connection ends, and nothing else happens.
void WhatCannotBe() {
	const Keys keys;
	const auto png  = Png(256, 256, 1);
	const auto head = [&](uint32_t number) { return ArtHead {.number = number, .coding = ArtCoding::Png, .width = 256, .height = 256, .bytes = static_cast<uint32_t>(png.size()), .stamp = 1}; };
	const auto say  = [](Line& line, const ArtHead& h) { Host::SayTo(line, [&](auto out) { return WriteArtHead(h, out); }); };
	const auto piece = [&](Line& line, uint32_t number, uint32_t offset, size_t bytes) { Host::SayTo(line, [&](auto out) { return WriteArtPiece({number, offset, std::span(png).first(bytes)}, out); }); };
	const std::vector<std::function<void(Line&, const ArtAsk&)>> wrong = {
		[&](Line& line, const ArtAsk& a) { say(line, head(a.number + 1)); },
		[&](Line& line, const ArtAsk& a) { say(line, head(a.number)); say(line, head(a.number)); },
		[&](Line& line, const ArtAsk& a) { piece(line, a.number, 0, 10); },
		[&](Line& line, const ArtAsk& a) { say(line, head(a.number)); piece(line, a.number, 1, 10); },
		[&](Line& line, const ArtAsk& a) { say(line, head(a.number)); piece(line, a.number + 1, 0, 10); },
		[&](Line& line, const ArtAsk& a) { auto h = head(a.number); h.bytes = 5; say(line, h); piece(line, a.number, 0, 10); },
		[&](Line& line, const ArtAsk&) {
			std::array<uint8_t, 64> out;
			line.Say(std::span<const uint8_t>(out).first(WriteControl(ControlKind::Now, out, [](ByteWriter& w) { w.U32(1); })));
		},
	};
	for (const auto& w: wrong) {
		Host host(keys);
		host.titles = Titles(1);
		host.art    = w;
		AppLibrary library;
		library.Connect(host.At(), keys.OfApp(), {});
		CHECK(Until([&] { return HasList(library, 1); }));
		CHECK(Never(library, Id("MADE10000"), ArtKind::Icon, SECOND_US) && host.connections > 1);
	}
	// Anything at all, a little changed.
	Host host(keys);
	host.titles = Titles(3);
	AppLibrary library;
	library.Connect(host.At(), keys.OfApp(), {});
	CHECK(Until([&] { return HasList(library, 3); }));
	std::mt19937 random(5);
	TitlePicture picture;
	for (int i = 0; i < 300; i++) {
		host.Do([&random](Line& line) {
			std::array<uint8_t, MAX_CONTROL> out;
			size_t                           size = 0;
			const auto                       all  = Titles(2);
			const std::array<uint8_t, 50>    some = {};
			switch (random() % 6) {
				case 0: size = WriteSystemNow({.step = RunStep::Running, .run = 1, .title = all[0].id}, out); break;
				case 1: size = WriteLibraryHead({static_cast<uint32_t>(1 + random() % 3), static_cast<uint32_t>(random() % 5)}, out); break;
				case 2: size = WriteTitleFacts(all[random() % 2], out); break;
				case 3: size = WriteRunReply({static_cast<uint32_t>(1 + random() % 3), RunAnswer::Failed, {}}, out); break;
				case 4: size = WriteArtHead({.number = static_cast<uint32_t>(1 + random() % 5), .coding = ArtCoding::Png, .width = 5, .height = 5, .bytes = 100, .stamp = 1}, out); break;
				default: size = WriteArtPiece({static_cast<uint32_t>(1 + random() % 5), 0, some}, out); break;
			}
			for (auto n = random() % 3; n > 0; n--) { // (the head stays: without it this is no message at all)
				out[CONTROL_HEAD_BYTES + random() % (size - CONTROL_HEAD_BYTES)] = static_cast<uint8_t>(random());
			}
			line.Say(std::span<const uint8_t>(out).first(size));
		});
		library.Status();
		library.Picture(Id("MADE10001"), ArtKind::Icon, 100, 100, picture);
		For(3000);
	}
	library.Connect(host.At(), keys.OfApp(), {});
	CHECK(Until([&] { return IsConnected(library); }));
}

void Unpacking() {
	TitlePicture picture;
	for (const auto format: {SDL_PIXELFORMAT_RGBA32, SDL_PIXELFORMAT_RGB24, SDL_PIXELFORMAT_BGRA32}) {
		const auto png = Png(40, 20, 3, format);
		CHECK(UnpackPng(png, {40, 20}, PictureSize {40, 20}, picture) && picture.width == 40 && picture.height == 20 && picture.rgba.size() == 40 * 20 * 4 && picture.rgba[3] == 255);
		CHECK(!UnpackPng(png, {39, 20}, {}, picture) && !UnpackPng(png, {40, 19}, {}, picture) && !UnpackPng(png, {99, 99}, PictureSize {20, 40}, picture) && picture.rgba.empty());
	}
	// Broken in every way: it says no, or gives a picture of the size that stands at its beginning.
	const auto   whole = Png(40, 20, 3);
	std::mt19937 random(9);
	for (size_t i = 0; i < whole.size(); i++) {
		CHECK(!UnpackPng(std::span(whole).first(i), {40, 20}, {}, picture) || picture.rgba.size() == 40 * 20 * 4);
	}
	for (int i = 0; i < 3000; i++) {
		auto broken = whole;
		for (auto n = 1 + random() % 4; n > 0; n--) {
			broken[random() % broken.size()] = static_cast<uint8_t>(random());
		}
		if (UnpackPng(broken, {64, 64}, {}, picture)) {
			CHECK(picture.width <= 64 && picture.height <= 64 && picture.rgba.size() == static_cast<size_t>(picture.width) * static_cast<size_t>(picture.height) * 4);
		}
	}
}

void KeptOnTheDisk() {
	for (const char* title: {"MADE10000", "a", "A-b_c-icon-small", "x-icon-small-0000000000000001", "12345678901234567890123456789012"}) {
		for (const auto kind: {ArtKind::Icon, ArtKind::Background, ArtKind::Logo, ArtKind::Start}) {
			for (const auto size: {ArtSize::Small, ArtSize::Large}) {
				for (const uint64_t stamp: {uint64_t {1}, ~uint64_t {0}, uint64_t {0x1234567890abcdef}}) {
					const ArtName name = {Id(title), kind, size, stamp};
					CHECK(NameOf(FileOf(name)) == name);
				}
			}
		}
	}
	CHECK(FileOf({Id("MADE10000"), ArtKind::Icon, ArtSize::Small, 255}) == "MADE10000-icon-small-00000000000000ff.png");
	for (const char* none: {"", ".png", "MADE10000.png", "MADE10000-icon-small-ff.png", "MADE10000-icon-small-00000000000000fg.png", "MADE10000-icon-00000000000000ff.png", "-icon-small-00000000000000ff.png",
	                        "MADE 10000-icon-small-00000000000000ff.png", "MADE10000-icon-small-00000000000000ff.png.new", "../x-icon-small-00000000000000ff.png",
	                        "123456789012345678901234567890123-icon-small-00000000000000ff.png"}) {
		CHECK(!NameOf(none));
	}

	const Folder         folder;
	const Keys           one, other;
	const auto           of  = KeptArt::FolderOf(folder.path, one.host.Shown());
	const auto           of2 = KeptArt::FolderOf(folder.path, other.host.Shown());
	KeptArt              kept(10000);
	std::vector<uint8_t> bytes(1000, 5), read;
	const auto           name = [](int i) { return ArtName {Id("MADE" + std::to_string(10000 + i)), ArtKind::Icon, ArtSize::Small, 1}; };
	fs::create_directories(of);
	fs::create_directories(folder.path / "mine");
	std::ofstream(of / "note.txt") << std::string(20000, 'x');           // what is not ours counts for nothing, and stays
	std::ofstream(folder.path / "mine" / FileOf(name(1))) << "x";
	const auto now = fs::file_time_type::clock::now();
	for (int i = 0; i < 10; i++) {
		kept.Store(i % 2 == 0 ? of : of2, name(i), bytes);
		fs::last_write_time((i % 2 == 0 ? of : of2) / FileOf(name(i)), now - std::chrono::hours(100 - i));
	}
	CHECK(folder.Files() == 12 && kept.Read(of, name(0), read) && read == bytes); // looked at: the oldest one is another now
	kept.Store(of, name(20), bytes);
	CHECK(folder.Files() == 11 && kept.Read(of, name(0), read) && !kept.Read(of2, name(1), read) && !kept.Read(of, name(2), read) && kept.Read(of2, name(3), read) && kept.Read(of, name(20), read));
	CHECK(fs::exists(of / "note.txt") && fs::exists(folder.path / "mine"));
	KeptArt again(10000); // the next start counts what is there
	again.Store(of, name(21), bytes);
	again.Store(of, name(22), bytes);
	CHECK(folder.Files() <= 12 && again.Read(of, name(22), read));
	again.Forget(folder.path / "mine");
	again.Forget(of2);
	CHECK(fs::exists(folder.path / "mine") && !fs::exists(of2) && fs::exists(of));
}

// As a player goes through them: twice, and none comes twice over the network.
void ManyTitles() {
	const Keys   keys;
	const Folder folder;
	for (const bool second: {false, true}) {
		Host host(keys);
		host.titles = Titles(300);
		AppLibrary     library;
		const uint64_t began = NowUs();
		library.Connect(host.At(), keys.OfApp(), folder.path);
		CHECK(Until([&] { return HasList(library, 300); }));
		const uint64_t    list = NowUs() - began;
		std::vector<bool> have(300);
		CHECK(Until([&] {
			library.Status();
			size_t       there = static_cast<size_t>(std::ranges::find(have, false) - have.begin());
			TitlePicture picture;
			for (size_t i = there; i < std::min<size_t>(there + 40, 300); i++) {
				have[i] = have[i] || library.Picture(Id("MADE" + std::to_string(10000 + i)), ArtKind::Icon, 200, 200, picture);
			}
			return there == 300;
		}, 60 * SECOND_US));
		std::printf("  300 titles, %s: the list after %.0f ms, all icons after %.0f ms, %u asked for\n", second ? "the second start" : "the first start", static_cast<double>(list) / 1000, static_cast<double>(NowUs() - began) / 1000, library.Asked());
		CHECK(library.Asked() == (second ? 0u : 300u));
	}
}

} // namespace

int main(int argc, char** argv) {
	NoErrorWindows();
	SomeOfThem some(argc, argv);
	const std::vector<std::pair<const char*, void (*)()>> tests = {
		{"how long it is looked for", HowLongItIsLookedFor},
		{"a list", AList},
		{"without a service", WithoutAService},
		{"start and close", StartAndClose},
		{"lost and back", LostAndBack},
		{"pictures", Pictures},
		{"pictures that do not come", PicturesThatDoNotCome},
		{"whose turn it is", WhoseTurnItIs},
		{"what cannot be", WhatCannotBe},
		{"unpacking", Unpacking},
		{"kept on the disk", KeptOnTheDisk},
		{"300 titles", ManyTitles},
	};
	for (const auto& [name, test]: tests) {
		if (some.Next(name)) {
			std::printf("%s\n", name);
			std::fflush(stdout);
			test();
		}
	}
	return Result();
}
