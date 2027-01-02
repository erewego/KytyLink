// The app whole, hidden: against a host in the same program, with a pad of SDL's that is not there.
//
// "window_tests against ADDRESS SECRETFILE [presses]" does the pad's part against a host in another program (made_up_host), which shakes the pad while its
// lower button is held, and then has Steam's menu open for a second. "window_tests pairs ASKS_AT ADDRESS LOG COMMANDS FOLDER" finds that program, is paired by it and connected by the keys, and
// each unpairs the other: its output goes to LOG, and it is told by lines that are added to COMMANDS.
// "window_tests library MADE_UP_SERVICE" starts that program and does with it all that a player does with the library, once with the keys, once with a pad and once with a pointer (Linux).
// "window_tests pointer" is short: the pointer of the window alone. So is "window_tests still": a page on which nothing moves.
// "window_tests pictures FOLDER" writes what is on the screen, to be looked at.
#include "app/window/appWindow.h"

#include "app/system/thisSystem.h"
#include "app/ui/pages.h"
#include "app/update/updater.h"
#include "session/announcer.h"
#include "session/hostPairing.h"
#include "session/hostSession.h"
#include "transport/sleeper.h"

#include "made-up-headset.h"
#include "made-up-parts.h"
#include "made-up-releases.h"
#include "made-up-title.h"
#include "made-up-video.h"
#include "own-name.h"
#include "pads-check.h"
#include "relay.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef __linux__
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;
#endif

using namespace KytyLink;

namespace {
// What a made-up gamescope says, and what is to be said of it.
struct MadeUpGamescope {
	GamescopeSays says;
	bool          gone = false;

	std::unique_ptr<GamescopeRoot> Root() {
		class Root final: public GamescopeRoot {
		public:
			explicit Root(MadeUpGamescope& of): m_of(of) {}
			bool Read(GamescopeSays& says) override {
				says = m_of.says;
				return !m_of.gone;
			}

		private:
			MadeUpGamescope& m_of;
		};
		return std::make_unique<Root>(*this);
	}
};


const std::string  SECRET_FILE = OwnName("window-tests.secret");
constexpr uint64_t SECOND_US   = 1000000;

void MakeSecret(SessionSecret& secret) {
	std::string text;
	for (int i = 0; i < 32; i++) {
		std::array<char, 3> two;
		std::snprintf(two.data(), two.size(), "%02x", (i * 37 + static_cast<int>(NowUs() >> (i % 8))) & 0xff);
		text += two.data();
	}
	std::filesystem::remove(SECRET_FILE);
	CHECK(SDL_SaveFile(SECRET_FILE.c_str(), text.data(), text.size()));
	std::filesystem::permissions(SECRET_FILE, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
	Error                   error;
	std::array<uint8_t, 32> bytes {};
	for (size_t i = 0; i < bytes.size(); i++) {
		bytes[i] = static_cast<uint8_t>(std::strtoul(text.substr(i * 2, 2).c_str(), nullptr, 16));
	}
	CHECK(secret.Set(bytes, error));
}

bool Reads(std::initializer_list<const char*> words, Options& options) {
	return ReadOptions(static_cast<int>(words.size()), words.begin(), options);
}

void TheOptions() {
	Options o;
	CHECK(Reads({"--secret", "a b", "--connect", "192.0.2.7", "--fullscreen", "--log", "l", "--size", "1920x1080", "--picture", "2560x1440", "--hidden", "--seconds", "5"}, o));
	CHECK(o.secret == "a b" && o.connect == "192.0.2.7" && o.fullscreen == true && o.hidden && o.log == "l" && o.width == 1920 && o.height == 1080 && o.seconds == 5 && o.picture_width == 2560 && o.picture_height == 1440);
	CHECK(o.face == Face::Automatic && Reads({}, o) && o.face == Face::Automatic && Reads({"--headset"}, o) && o.face == Face::Headset);
	CHECK(Reads({"--window", "--fullscreen"}, o) && o.face == Face::Window && o.fullscreen == true && Reads({"--fullscreen", "--headset"}, o) && o.face == Face::Headset);
	CHECK(Reads({"--window"}, o) && o.face == Face::Window && o.fullscreen == false);
	CHECK(Reads({"--steam", "a b"}, o) && o.steam == "a b" && o.task == Task::Play && !Reads({"--steam"}, o));
	CHECK(Reads({"--install"}, o) && !o.yes && !o.older && Reads({"--install", "--yes"}, o) && o.yes && !o.older && Reads({"--install", "--yes", "--older"}, o) && o.yes && o.older);
	CHECK(Reads({"--install", "--hidden"}, o) && o.task == Task::Install && o.hidden && Reads({"--fullscreen", "--remove"}, o) && o.task == Task::Remove && Reads({}, o) && o.task == Task::Play);
	CHECK(Reads({}, o) && o.plain && Reads({"--fullscreen"}, o) && o.plain); // what may be handed over to Steam: nothing that was said by hand
	for (const auto& words: std::initializer_list<std::vector<const char*>> {{"--window"}, {"--headset"}, {"--hidden"}, {"--fullscreen", "--headset"}, {"--fullscreen", "--hidden"}, {"--connect", "192.0.2.7"}, {"--log", "l"}, {"--install"}, {"--fullscreen", "--remove"}, {"--seconds", "1"}}) {
		CHECK(ReadOptions(static_cast<int>(words.size()), words.data(), o) && !o.plain);
	}
	CHECK(Reads({"--fullscreen", "--window", "--secret", "s"}, o) && o.face == Face::Window && o.fullscreen == true && !o.hidden && o.connect.empty() && o.width == 1280 && !o.full_colour.has_value());
	CHECK(Reads({}, o) && !o.mark_video && Reads({"--mark-video"}, o) && o.mark_video);
	CHECK(Reads({}, o) && !o.stereo && Reads({"--stereo"}, o) && o.stereo && !o.plain);
	CHECK(Reads({"--window"}, o) && !o.plain_vibration && !o.grip_haptics && Reads({"--plain-vibration"}, o) && o.plain_vibration && !o.grip_haptics);
	CHECK(Reads({"--grip-haptics"}, o) && o.grip_haptics && !o.plain_vibration);
	CHECK(Reads({"--full-colour", "on"}, o) && o.full_colour == true && Reads({"--full-colour", "off"}, o) && o.full_colour == false && !Reads({"--full-colour"}, o) && !Reads({"--full-colour", "yes"}, o));
	CHECK(!o.pacing && Reads({"--due-times", "off"}, o) && o.pacing == Pacing::Off && Reads({"--due-times", "on"}, o) && o.pacing == Pacing::Automatic && Reads({"--due-times", "even"}, o) && o.pacing == Pacing::Even);
	CHECK(Reads({"--due-times", "compare"}, o) && o.pacing == Pacing::Compare && !Reads({"--due-times", "yes"}, o) && !Reads({"--due-times"}, o));
	CHECK(Reads({}, o) && !o.fullscreen.has_value() && o.secret.empty() && o.keys.empty() && Reads({"--connect", "192.0.2.7", "--keys", "k"}, o) && o.keys == "k");
	CHECK(Reads({"--asks-at", "127.0.0.1:5"}, o) && o.asks_at == "127.0.0.1:5" && !Reads({"--asks-at", "nowhere"}, o));
	CHECK(!Reads({"--secret"}, o) && !Reads({"--secret", ""}, o) && !Reads({"--secret", "s", "--keys", "k"}, o));
	for (const char* bad: {"1920", "1920x", "x1080", "0x5", "5x0", "-5x5", "5x5x5", "99999x5", " 5x5", "5x 5"}) {
		CHECK(!Reads({"--secret", "s", "--size", bad}, o) && !Reads({"--secret", "s", "--picture", bad}, o));
	}
	CHECK(!Reads({"--secret", "s", "--seconds", "0"}, o) && !Reads({"--secret", "s", "--seconds", "5s"}, o) && !Reads({"--secret", "s", "--what", "5"}, o));
	Address a;
	CHECK(ReadHost("192.0.2.7", a) && a.port == DEFAULT_PORT && ReadHost("192.0.2.7:5", a) && a.port == 5);
	CHECK(ReadHost("2001:db8::7", a) && a.family == Family::V6 && a.port == DEFAULT_PORT && ReadHost("[2001:db8::7]:5", a) && a.port == 5);
	CHECK(!ReadHost("", a) && !ReadHost("system", a) && !ReadHost("192.0.2", a) && !ReadHost("192.0.2.7:", a));
}

// What the pages are told, without a window.
void TheData() {
	MadeUpSession   session;
	MadeUpLibrary   library; // there is no service
	SessionSecret   secret;
	PagesData       data(session, library, secret);
	const std::string version = data.State().version; // this app's, for the last line of the settings
	CHECK(std::ranges::count(version, '.') == 2 && version.find_first_not_of("0123456789.") == std::string::npos);
	const PlayerCan can {.width = 2560, .height = 1440};
	uint64_t        now    = 10 * SECOND_US;
	const auto      follow = [&](uint64_t later = 0) -> const AppState& {
		now += later;
		data.Follow(session.status, can, now);
		return data.State();
	};
	const auto connect = [&](const std::string& system, const PlayerCan& with) { // whether there is a service is known in the next frame
		data.Connect(system);
		CHECK(session.status.link == LinkStep::None);
		data.Follow(session.status, with, now);
	};
	CHECK(follow().link == LinkStep::None && data.State().step == TitleStep::None && !data.ShowsTitle() && data.State().systems.empty());
	CHECK(!data.State().may_start && !data.State().has_service && !data.State().sound_moves && !data.State().may_pair); // so the pages offer nothing that does nothing
	data.FindAt("nowhere");
	CHECK(follow().problem == Problem::NotFound && data.State().systems.empty());
	data.DismissProblem();
	CHECK(follow().problem == Problem::None);
	data.FindAt("192.0.2.7");
	data.FindAt("192.0.2.7:47800"); // the same
	CHECK(follow().systems.size() == 1 && data.State().systems[0].paired && data.State().problem == Problem::None);
	const std::string system = data.State().systems[0].id;
	CHECK(data.State().systems[0].address == "192.0.2.7" && data.State().systems[0].name == "192.0.2.7");

	CHECK(!data.HasTitle()); // so a newer version of the app may be put in place
	connect(system, can);
	CHECK(data.HasTitle());
	CHECK(data.State().link == LinkStep::Connecting && library.to == session.to && library.kept.empty() && session.to.port == DEFAULT_PORT && session.can.width == 2560 && data.State().system == system);
	session.status = {.connection = 1, .link = LinkStep::Connected, .figures = {.asked = {2560, 1440}, .shown = {1920, 1080}}};
	CHECK(follow().step == TitleStep::Loading && data.State().show == Show::Pages && !data.ShowsTitle()); // the window is not black meanwhile
	library.lacks = false;
	CHECK(data.Lacks("MADE1", Art::Start, 1280, 720)); // without a service there are none
	CHECK(data.State().figures.asked == PictureSize {} && data.State().figures.shown.width == 1920);
	session.status.picture = true;
	CHECK(follow().step == TitleStep::Running && data.State().show == Show::Nothing && data.ShowsTitle());
	data.OpenPanel();
	CHECK(follow().show == Show::Panel && data.ShowsTitle());
	data.ShowPages();
	CHECK(follow().show == Show::Pages && !data.ShowsTitle());
	data.Continue();
	CHECK(follow().show == Show::Nothing && session.status.link == LinkStep::Connected); // nothing was changed, so it is the same connection

	// Another size: from the next connection on, which is made when the player goes back to the title.
	auto settings    = data.State().settings;
	settings.picture = {1280, 800};
	data.Set(settings);
	CHECK(follow().settings.picture == settings.picture && session.status.link == LinkStep::Connected);
	data.Continue();
	CHECK(session.status.link == LinkStep::Connecting && session.can.width == 1280 && session.can.height == 800 && follow().link == LinkStep::Connecting);

	// It is lost for a moment: nothing is said. For longer: it is.
	session.status = {.connection = 2, .link = LinkStep::Connected, .picture = true};
	follow();
	session.status = {.link = LinkStep::Connecting, .picture = true};
	CHECK(follow(SECOND_US).link == LinkStep::Connected && data.ShowsTitle());
	CHECK(follow(2 * SECOND_US).link == LinkStep::Connecting && !data.ShowsTitle());
	session.status = {.connection = 3, .link = LinkStep::Connected, .picture = true};
	CHECK(follow().link == LinkStep::Connected && data.ShowsTitle());
	session.status = {.problem = Problem::Ended};
	CHECK(follow().problem == Problem::Ended && data.State().link == LinkStep::None && !data.ShowsTitle());
	data.DismissProblem();
	CHECK(follow().problem == Problem::None && data.State().system == system && !data.HasTitle());

	// Put away and taken up again: the system is looked for as after a loss, and otherwise not. One that nobody was connected to is left alone.
	connect(system, can);
	CHECK(!session.again && !library.again);
	session.status = {.connection = 4, .link = LinkStep::Connected, .picture = true};
	follow();
	data.Rest();
	CHECK(session.status.link == LinkStep::None && follow().link == LinkStep::None);
	data.WakeUp();
	follow();
	CHECK(session.status.link == LinkStep::Connecting && session.again && library.again && data.State().system == system);
	data.Disconnect();
	follow();
	data.Rest();
	data.WakeUp();
	follow();
	CHECK(session.status.link == LinkStep::None);

	// Unpaired while it is connected; and no more systems than there is room for.
	connect(system, can);
	data.Unpair(system);
	CHECK(session.status.link == LinkStep::None && follow().systems.empty() && data.State().system.empty());
	data.Connect(system);
	CHECK(session.status.link == LinkStep::None);
	const std::string first = data.AddSystem("192.0.2.1");
	connect(first, can);
	for (int i = 2; i < 40; i++) {
		data.AddSystem("192.0.2." + std::to_string(i));
	}
	CHECK(data.State().systems.size() == 16 && data.State().systems[0].id == first); // the one that is used stays
	connect(std::string(data.State().systems[15].id), can);
	CHECK(session.to.bytes[3] == 39);
	// HDR: what the screen has and the player wants, said at each connection and when it changes in one.
	PlayerCan bright = can;
	bright.hdr       = true;
	const auto look  = [&](const PlayerCan& now_can) -> const AppState& {
		data.Follow(session.status, now_can, now);
		return data.State();
	};
	CHECK(!session.can.hdr && !look(can).screen_hdr);
	session.status = {.connection = 5, .link = LinkStep::Connected, .picture = true};
	CHECK(look(bright).screen_hdr && session.can.hdr && session.status.connection == 5); // the window went to another screen
	settings     = data.State().settings;
	settings.hdr = false;
	data.Set(settings);
	CHECK(look(bright).screen_hdr && !session.can.hdr && session.status.connection == 5);
	connect(first, bright);
	CHECK(!session.can.hdr);
	settings.hdr = true;
	data.Set(settings);
	connect(first, bright);
	CHECK(session.can.hdr && !look(can).screen_hdr && !session.can.hdr);

	// Full colour: what the graphics card can and the player wants. What runs is what was agreed on, and nothing else.
	PlayerCan full   = can;
	full.full_colour = true;
	session.status   = {.connection = 5, .link = LinkStep::Connected, .picture = true};
	settings.full_colour = false;
	data.Set(settings);
	look(full);
	CHECK(!session.can.full_colour);
	settings.full_colour = true;
	data.Set(settings);
	const int asked = session.wishes;
	CHECK(!look(full).figures.full_colour && session.can.full_colour && session.wishes == asked + 1);
	session.status.agreed.codec = Codec::PyroWave1Full;
	CHECK(look(full).figures.full_colour && session.wishes == asked + 1);
	look(can); // there was no room for it on the card
	CHECK(!session.can.full_colour && session.wishes == asked + 2 && data.State().settings.full_colour);
	connect(first, can);
	CHECK(!session.can.full_colour);
	look(full);
	connect(first, full);
	CHECK(session.can.full_colour);
	settings.full_colour = false;
	data.Set(settings);
	session.status = {.connection = 6, .link = LinkStep::Connected, .picture = true};
	CHECK(!look(can).figures.full_colour && !session.can.full_colour);

	// What was said at the start goes before the setting until that is changed.
	look(full);
	data.FullColour(true);
	look(full);
	CHECK(session.can.full_colour && !data.State().settings.full_colour);
	settings.most_mbit = 200; // another one
	data.Set(settings);
	look(full);
	CHECK(session.can.full_colour);
	settings.most_mbit   = 0;
	settings.full_colour = true;
	data.Set(settings);
	settings.full_colour = false;
	data.Set(settings);
	look(full);
	CHECK(!session.can.full_colour);
	look(can);

	// Frame pacing: a host is asked for the times when pictures are due whatever is set, and never for a headset (below). Even at first. What was said at the start goes before the setting until that is changed.
	CHECK(session.can.due_times && data.Paces() == Pacing::Even);
	const int before_pacing = session.wishes;
	for (const auto& [set, runs]: {std::pair {FramePacing::Automatic, Pacing::Automatic}, {FramePacing::Even, Pacing::Even}, {FramePacing::Off, Pacing::Off}, {FramePacing::Automatic, Pacing::Automatic}}) {
		settings.pacing = set;
		data.Set(settings);
		look(can);
		CHECK(data.Paces() == runs && session.can.due_times);
	}
	CHECK(session.wishes == before_pacing);
	data.Paces(Pacing::Compare);
	settings.most_mbit = 200;
	data.Set(settings);
	CHECK(data.Paces() == Pacing::Compare && look(can).settings.pacing == FramePacing::Automatic && session.can.due_times && look(can).pacing_compares);
	data.Paces(Pacing::Off);
	CHECK(look(can).pacing_said == FramePacing::Off && !look(can).pacing_compares);
	data.Paces(Pacing::Compare);
	settings.most_mbit = 0;
	settings.pacing    = FramePacing::Off;
	data.Set(settings);
	look(can);
	CHECK(data.Paces() == Pacing::Off && !look(can).pacing_compares && !look(can).pacing_said);
	settings.pacing = FramePacing::Automatic;
	data.Set(settings);
	look(can);

	// Bitrate, brightness and tone mapping go to the host at once, once each time.
	session.status     = {.connection = 6, .link = LinkStep::Connected, .picture = true};
	look(can);
	const int before   = session.wishes;
	settings.most_mbit = 100;
	settings.tone      = ToneStyle::Contrast;
	settings.brightness = 5;
	data.Set(settings);
	look(can);
	look(can);
	CHECK(session.wishes == before + 1 && session.can.ceiling_kbit == 100000 && session.can.look == (SdrLook {100, ToneMapping::Contrast}));
	connect(first, can);
	CHECK(session.can.ceiling_kbit == 100000 && session.can.look == (SdrLook {100, ToneMapping::Contrast}));
	// The frame rate: the lower of the screen's and the player's, at once, once each time.
	session.status = {.connection = 6, .link = LinkStep::Connected, .picture = true};
	PlayerCan quick = can;
	const auto wants = [&](uint32_t screen, uint32_t set) {
		quick.rate          = screen;
		settings.frame_rate = set;
		data.Set(settings);
		look(quick);
		CHECK(data.State().screen_rate == screen);
		return session.can.rate;
	};
	CHECK(wants(144000, 0) == 144000 && wants(144000, 40) == 40000 && wants(280000, 120) == 120000 && wants(59940, 60) == 59940 && wants(60000, 120) == 60000 && wants(119880, 30) == 30000);
	const int said = session.wishes;
	look(quick);
	CHECK(session.wishes == said && wants(144000, 30) == 30000 && session.wishes == said && wants(144000, 0) == 144000 && session.wishes == said + 1 && session.status.connection == 6);
	settings.frame_rate = 90;
	data.Set(settings);
	connect(first, quick);
	CHECK(session.can.rate == 90000);
	wants(can.rate, 0);
	// What its screen can goes with HDR, and with nothing else.
	bright.light   = LightOfNits(800, 400, 0.01f);
	session.status = {.connection = 6, .link = LinkStep::Connected, .picture = true};
	look(bright);
	CHECK(session.can.hdr && session.can.light == bright.light);
	bright.light = LightOfNits(1200, 400, 0.01f);
	look(bright);
	CHECK(session.can.light == bright.light);
	settings.hdr = false;
	data.Set(settings);
	look(bright);
	CHECK(!session.can.hdr && !session.can.light);
	settings.hdr = true;
	data.Set(settings);
	// Each step is the same part of the brightness, down to one end and up to the other.
	const std::array<uint32_t, 11> whites = {300, 277, 257, 237, 219, 203, 176, 153, 133, 115, 100};
	for (int i = -5; i <= 5; i++) {
		CHECK(PagesData::WhiteOf(i) == whites[static_cast<size_t>(i + 5)]);
	}
	// They are grey only while a title runs that they do nothing for, or a host that does not know them.
	const auto makes = [&](std::optional<bool> title_hdr, Colour colour, bool picture = true) {
		session.status = {.connection = 7, .link = LinkStep::Connected, .picture = picture, .agreed = {.colour = colour, .title_hdr = title_hdr}};
		return look(can).makes_sdr;
	};
	CHECK(makes(true, Colour::Sdr709) && !makes(false, Colour::Sdr709) && !makes(true, Colour::Hdr10) && !makes({}, Colour::Sdr709) && makes(false, Colour::Sdr709, false));
	session.status = {};
	CHECK(look(can).makes_sdr);
	// A VR title is SDR itself; in a headset the app makes it brighter, in a window nobody does.
	const auto here = [&](bool eyes) {
		session.status = {.connection = 7, .link = LinkStep::Connected, .picture = true, .agreed = {.eyes = eyes, .title_hdr = false}};
		return look(can).brightens_here;
	};
	CHECK(!here(true));
	data.InHeadset(false);
	CHECK(here(true) && !here(false));
	// A flat one in HDR that the headset does not show so is made SDR here, by the same steps.
	for (const bool shown: {true, false}) {
		session.status         = {.connection = 7, .link = LinkStep::Connected, .picture = true, .agreed = {.colour = Colour::Hdr10, .title_hdr = true}};
		session.status.figures = {.hdr = shown};
		const auto& state      = look(can);
		CHECK(state.whitens_here == !shown && !state.brightens_here && !state.makes_sdr);
	}
	session.status = {};
	look(can);
	// In a headset its own rate counts, but for a hair; that it is another one after all is told.
	data.InHeadset(false);
	settings.frame_rate = 30;
	data.Set(settings);
	quick.rate = 90000;
	look(quick);
	connect(first, quick);
	const int in_headset = session.wishes;
	CHECK(session.can.rate == 90000);
	quick.rate = 90100;
	look(quick);
	CHECK(session.can.rate == 90000 && session.wishes == in_headset);
	quick.rate = 72050;
	look(quick);
	quick.rate = 71950;
	look(quick);
	CHECK(session.can.rate == 72050 && session.wishes == in_headset + 1);
	// The sign for a weak network: as the player wants it, and not in a headset.
	{
		PagesData  flat(session, library, secret);
		const auto signs = [&](PagesData& d, bool weak) {
			d.HasWeakNetwork(weak);
			return d.State().weak_network;
		};
		CHECK(!flat.State().weak_network && signs(flat, true) && !signs(flat, false) && !signs(data, true));
		flat.Set({.warns = false});
		CHECK(!signs(flat, true));
	}
	CHECK(!data.IsOver());
	data.Quit();
	CHECK(data.IsOver());
}

// A system with a service, as the pages are told of it.
class Served {
public:
	MadeUpSession session;
	MadeUpLibrary library;
	SessionSecret secret;
	PagesData     data {session, library, secret};
	std::string   system;

	// What goes on there when the player picks it.
	explicit Served(const SystemNow& first = {.may_start = true}) {
		library.lacks   = false;
		library.missing = false;
		for (const char* id: {"MADE1", "MADE2", "MADE3"}) {
			library.titles.push_back({.list = 1, .id = Id(id), .name = MadeUpLibrary::Words((std::string("Name ") + id).c_str()), .vr = std::string_view(id) == "MADE3"});
		}
		system = data.AddSystem("192.0.2.7");
		data.Connect(system);
		CHECK(Follow().link == LinkStep::Connecting && session.status.link == LinkStep::None);
		CHECK(!data.Lacks("MADE1", Art::Start, 1280, 720)); // whether there is a library is not known yet
		library.status = {.service = ServiceIs::There, .link = LinkStep::Connected, .now = first, .titles = 1};
		Follow();
		CHECK(!data.Lacks("MADE1", Art::Start, 1280, 720)); // now it is as the library says
		library.lacks = true;
		CHECK(data.Lacks("MADE1", Art::Start, 1280, 720));
	}
	const AppState& Follow(uint64_t later_us = 16000) {
		m_now += later_us;
		data.Follow(session.status, {.width = 1280, .height = 720}, m_now);
		return data.State();
	}
	const AppState& Now(const SystemNow& now) {
		library.status.now = now;
		return Follow();
	}
	const AppState& Answer(RunAnswer what, const char* text = "") {
		library.status.reply = RunReply {1, what, MadeUpLibrary::Words(text)};
		return Follow();
	}
	const AppState& Picture(bool headset = false) { // of the title is here, by a connection that was told of a headset or not
		session.status = {.connection = ++m_connections, .link = LinkStep::Connected, .picture = true, .headset = headset};
		return Follow();
	}
	// The player goes to the title that runs.
	const AppState& See() {
		data.Continue();
		CHECK(Goes());
		return Picture();
	}
	// The library is there, after Connect.
	void Arrives(const SystemNow& now) {
		library.status = {.service = ServiceIs::There, .link = LinkStep::Connected, .now = now, .titles = 2};
		Follow();
	}
	void PickAnew(const SystemNow& now) {
		data.Connect(system);
		Follow();
		Arrives(now);
	}
	[[nodiscard]] bool Goes() const { return session.status.link == LinkStep::Connecting; }
	[[nodiscard]] bool Shows() { return data.ShowsTitle() && data.State().show == Show::Nothing && data.State().step == TitleStep::Running; }
	[[nodiscard]] bool Says(Problem problem, const std::string& title = "", const std::string& note = "") {
		const auto& s = data.State();
		return s.problem == problem && (problem == Problem::None || (s.problem_title == title && s.problem_note == note));
	}

	static TitleId Id(const char* text) { return MadeUpLibrary::Id(text); }
	static SystemNow Runs(RunStep step, uint32_t run, const char* title, bool takes = false) { return {.step = step, .run = run, .title = Id(title), .name = MadeUpLibrary::Words("There"), .takes_app = takes, .may_start = true}; }
	static SystemNow Over(uint32_t run, RunEnd why, const char* title, const char* text = "") { return {.may_start = true, .last = SystemNow::Last {run, why, Id(title), MadeUpLibrary::Words(text)}}; }

private:
	uint64_t m_now         = 10 * SECOND_US;
	uint32_t m_connections = 0;
};

// The system's own screen as an entry of the library: a title that is started there takes its place at the app as well, and the screen comes back after it.
void TheScreen() {
	using Ask       = MadeUpLibrary::Ask;
	const auto runs = [](RunStep step, uint32_t run, const char* title, bool takes = false) { return Served::Runs(step, run, title, takes); };
	const auto over = [](uint32_t run, RunEnd why, const char* title, const char* text = "") { return Served::Over(run, why, title, text); };
	const auto id   = Served::Id;
	// Started from the pages, and its picture is here, as run 5.
	const auto begin = [&](Served& s) {
		s.library.titles.push_back({.list = 1, .id = id("SCREEN"), .name = MadeUpLibrary::Words("Steam"), .screen = true});
		s.library.status.titles++;
		CHECK(s.Follow().titles.size() == 4 && s.data.State().titles[3].screen && !s.data.State().titles[0].screen);
		s.data.Start("SCREEN", false, "");
		s.Answer(RunAnswer::Accepted);
		s.Now(runs(RunStep::Running, 5, "SCREEN", true));
		CHECK(s.Goes());
		s.Picture();
		CHECK(s.Shows() && s.library.asks.size() == 1 && s.data.State().plays_on); // it is heard there as well
	};
	const Ask back {.start = true, .title = id("SCREEN")};
	{ // over to the title, by a connection of its own and as player 1, and back without a word when the player has left it
		Served s;
		begin(s);
		s.data.Play(2);
		s.Follow();
		const auto& state = s.Now(runs(RunStep::Starting, 6, "MADE2"));
		CHECK(s.session.status.link == LinkStep::None && !s.data.ShowsTitle() && state.show == Show::Pages && state.step == TitleStep::Starting && state.title == "MADE2" && s.Says(Problem::None));
		s.Now(runs(RunStep::Loading, 6, "MADE2", true));
		CHECK(s.Goes() && s.session.can.player == 1);
		s.Picture();
		s.Now(runs(RunStep::Running, 6, "MADE2", true));
		CHECK(s.Shows() && s.library.asks.size() == 1 && !state.plays_on);

		s.Now(over(6, RunEnd::Quit, "MADE2"));
		CHECK(s.Says(Problem::None) && s.library.asks.size() == 2 && s.library.asks.back() == back && state.step == TitleStep::Starting && state.title == "SCREEN");
		s.Answer(RunAnswer::NotYet); // it is only just being put away: once a second, and nothing is said of it
		s.Follow(500000);
		CHECK(s.library.asks.size() == 2 && s.Says(Problem::None) && state.step == TitleStep::Starting);
		s.Follow(600000);
		CHECK(s.library.asks.size() == 3 && s.library.asks.back() == back);
		s.Answer(RunAnswer::Accepted);
		s.Now(runs(RunStep::Running, 7, "SCREEN", true));
		CHECK(s.Goes());
		s.Picture();
		CHECK(s.Shows());
		// And once more, from there.
		s.Now(runs(RunStep::Starting, 8, "MADE1"));
		s.Now(runs(RunStep::Running, 8, "MADE1", true));
		CHECK(s.Goes());
		// Closed from here: nothing is said either.
		s.Picture();
		s.data.CloseTitle("MADE1");
		s.Answer(RunAnswer::Accepted);
		s.Now(over(8, RunEnd::Asked, "MADE1"));
		CHECK(s.Says(Problem::None) && s.library.asks.back() == back && s.library.asks.size() == 5);
	}
	{ // the session hears of its end before the library says why: nothing is said of that
		Served s;
		begin(s);
		s.session.status = {.problem = Problem::Ended};
		CHECK(s.Follow().problem == Problem::None);
		s.Now(runs(RunStep::Starting, 6, "MADE2"));
		CHECK(s.Says(Problem::None));
		s.Now(runs(RunStep::Running, 6, "MADE2", true));
		CHECK(s.Goes());
	}
	for (const auto& [why, problem]: {std::pair {RunEnd::Crashed, Problem::TitleCrashed}, {RunEnd::NotStarted, Problem::NotStarted}, {RunEnd::Asked, Problem::TitleClosed}}) { // what has to be said is read first
		Served s;
		begin(s);
		s.Now(runs(RunStep::Starting, 6, "MADE2"));
		s.Now(over(6, why, "MADE2", "Why"));
		CHECK(s.Says(problem, "Name MADE2", "Why") && s.library.asks.size() == 1);
		s.Follow(20 * SECOND_US);
		CHECK(s.library.asks.size() == 1);
		s.data.DismissProblem();
		s.Follow();
		CHECK(s.Says(Problem::None) && s.library.asks.size() == 2 && s.library.asks.back() == back);
		s.Answer(RunAnswer::Failed, "Steam is not running");
		CHECK(s.Says(Problem::NotStarted, "Name SCREEN", "Steam is not running") || s.Says(Problem::NotStarted, "Steam", "Steam is not running"));
		s.data.DismissProblem();
		CHECK(s.Follow(20 * SECOND_US).step == TitleStep::None && s.library.asks.size() == 2); // it is not asked for again and again
	}
	{ // it does not come back for a long time: that is said in the end
		Served s;
		begin(s);
		s.Now(runs(RunStep::Running, 6, "MADE2", true));
		s.Picture();
		s.Now(over(6, RunEnd::Quit, "MADE2"));
		for (int second = 0; second < 110 && s.Says(Problem::None); second++) {
			s.Answer(RunAnswer::NotYet);
			s.Follow(SECOND_US);
		}
		CHECK(s.data.State().problem == Problem::NotStarted && s.library.asks.size() > 90 && s.library.asks.size() < 105);
	}
	{ // who looks at the pages is not taken anywhere, and nothing comes back by itself
		Served s;
		begin(s);
		s.data.ShowPages();
		s.Follow();
		s.Now(runs(RunStep::Starting, 6, "MADE2"));
		s.Now(runs(RunStep::Running, 6, "MADE2", true));
		CHECK(!s.Goes() && s.session.status.link == LinkStep::None && s.data.State().show == Show::Pages && s.data.State().title == "MADE2");
		s.See();
		CHECK(s.Shows());
		s.Now(over(6, RunEnd::Quit, "MADE2"));
		CHECK(s.library.asks.size() == 1);
	}
	{ // a player who picks another title on the way back gets that one
		Served s;
		begin(s);
		s.Now(runs(RunStep::Running, 6, "MADE2", true));
		s.Picture();
		s.Now(over(6, RunEnd::Quit, "MADE2"));
		s.data.Start("MADE1", false, "");
		CHECK(s.library.asks.size() == 3 && s.library.asks.back().title == id("MADE1"));
		s.Answer(RunAnswer::Accepted);
		s.Now(runs(RunStep::Running, 7, "MADE1", true));
		CHECK(s.Goes());
		s.Picture();
		s.Now(over(7, RunEnd::Quit, "MADE1"));
		CHECK(s.library.asks.size() == 3);
	}
	{ // a title for a headset: into it, and out of it again when the screen is back
		Served s;
		s.data.MayGoIntoHeadset();
		begin(s);
		CHECK(!s.data.WantsHeadset());
		auto vr    = runs(RunStep::Loading, 6, "MADE3", true);
		vr.headset = true;
		s.Now(vr);
		CHECK(s.data.WantsHeadset() && !s.Goes());
		s.data.InHeadset(true);
		s.Follow();
		CHECK(s.Goes() && s.data.State().headset && !s.session.can.due_times && s.data.Paces() == Pacing::Off);
		s.Picture(true);
		s.Now(over(6, RunEnd::Quit, "MADE3"));
		CHECK(!s.data.WantsHeadset() && s.Says(Problem::None) && s.library.asks.back() == back);
		s.data.OutOfHeadset();
		s.Answer(RunAnswer::Accepted);
		s.Now(runs(RunStep::Running, 7, "SCREEN", true));
		CHECK(s.Goes() && !s.data.WantsHeadset() && !s.data.State().headset && s.session.can.due_times);
	}
	{ // a title in place of another one, without the screen: nobody goes over by himself, as before
		Served s;
		begin(s);
		s.Now(over(5, RunEnd::Quit, "SCREEN"));
		s.data.DismissProblem();
		s.Now(runs(RunStep::Running, 6, "MADE1", true));
		s.See();
		s.Now(runs(RunStep::Running, 7, "MADE2", true));
		CHECK(!s.Goes() && s.session.status.link == LinkStep::None);
	}
}

// A window that may go into a headset: which titles want it, and when the session is opened.
void TheHeadset() {
	using Runs    = RunStep;
	const auto vr = [](RunStep step, bool takes) {
		SystemNow now = Served::Runs(step, 6, "MADE3", takes);
		now.headset   = true;
		return now;
	};
	const auto start = [&](Served& s) { // up to where the headset is looked for
		s.data.Start("MADE3", true, "");
		s.Answer(RunAnswer::Accepted);
		s.Now(vr(Runs::Loading, false));
		CHECK(!s.data.WantsHeadset() && !s.Goes()); // a start that fails puts nobody into it
		s.Now(vr(Runs::Loading, true));
	};
	{ // from the start to the end of the title
		Served s;
		s.data.MayGoIntoHeadset();
		start(s);
		CHECK(s.data.WantsHeadset() && !s.Goes() && s.Follow(SECOND_US).problem == Problem::None && !s.Goes()); // the session waits for the answer
		s.data.InHeadset(true);
		s.Follow();
		CHECK(s.Goes() && !s.session.again && s.data.WantsHeadset() && s.data.State().headset);
		s.Picture(true);
		CHECK(s.Shows() && s.data.WantsHeadset() && !s.Goes());
		// It starts itself again, and is flat for a while.
		s.session.status = {.problem = Problem::Ended};
		s.Follow();
		CHECK(s.data.WantsHeadset());
		s.Now(vr(Runs::Starting, false));
		s.Follow(5 * SECOND_US);
		CHECK(s.data.WantsHeadset() && !s.Goes());
		s.Now(vr(Runs::Loading, true));
		CHECK(s.Goes() && s.session.again && s.data.WantsHeadset());
		s.Picture(true);
		CHECK(s.data.WantsHeadset());
		// The room: told as often as it is another one. What the TV shows: as the system says it, or as the player here chooses it.
		const PlayerCan in {.two_eyes = true, .room = {3000, 2500}};
		auto&           told   = s.session.status;
		const auto      look   = [&](const PlayerCan& can) { s.data.Follow(told, can, 90 * SECOND_US); return s.session.wishes; };
		const auto      choose = [&](TvPicture tv) {
			auto settings = s.data.State().settings;
			settings.tv   = tv;
			s.data.Set(settings);
		};
		told.headset     = true;
		told.agreed.eyes = true;
		int said         = look(in);
		CHECK(s.session.can.room == in.room && s.session.can.tv == TvShows::NotSaid && s.data.State().tv_row && !s.data.State().tv_known);
		const auto answer = [&](TvShows tv) { told.tv = tv; told.tv_said++; };
		const auto shows  = [&](TvPicture tv) { return s.data.State().settings.tv == tv; };
		answer(TvShows::BothEyes);
		CHECK(look(in) == said && s.data.State().tv_known && shows(TvPicture::BothEyes));
		choose(TvPicture::Off);
		CHECK(look(in) == said + 1 && look(in) == said + 1 && s.session.can.tv == TvShows::Black && s.session.can.room == in.room && shows(TvPicture::Off));
		answer(TvShows::Black);
		CHECK(look(in) == said + 1 && shows(TvPicture::Off));
		answer(TvShows::OneEye); // changed there
		CHECK(look(in) == said + 1 && shows(TvPicture::OneEye));
		choose(TvPicture::BothEyes);
		CHECK(look(in) == said + 2);
		answer(TvShows::OneEye); // the system does not take it, or somebody there was later: the same value as before counts all the same
		CHECK(look(in) == said + 2 && shows(TvPicture::OneEye));
		answer(TvShows::BothEyes); // somebody there, at the same moment as the player here
		choose(TvPicture::Off);
		CHECK(look(in) == ++said + 2 && s.session.can.tv == TvShows::Black && shows(TvPicture::Off));
		answer(TvShows::Black);
		CHECK(look(in) == said + 2 && shows(TvPicture::Off));
		CHECK(look({.two_eyes = true, .room = {2000, 1500}}) == said + 3 && s.session.can.tv == TvShows::NotSaid && look(in) == said + 4); // (another wish is no choice)
		// The player looks at the pages: out, and the host is told nothing new.
		const int wishes = s.session.wishes;
		s.data.ShowPages();
		look(in);
		CHECK(!s.data.WantsHeadset());
		s.data.OutOfHeadset();
		s.data.Follow(s.session.status, {.width = 1280, .height = 720, .rate = 30000}, 100 * SECOND_US);
		CHECK(!s.data.State().headset && s.data.State().follows_eyes && s.session.wishes == wishes && s.session.status.link == LinkStep::Connected);
		// (But what he chooses for the TV there goes to the host, and nothing else of the window.)
		choose(TvPicture::BothEyes);
		s.data.Follow(s.session.status, {.width = 1280, .height = 720, .rate = 30000}, 100 * SECOND_US);
		CHECK(s.session.wishes == wishes + 1 && s.session.can.tv == TvShows::BothEyes && s.session.can.room == in.room && s.data.State().tv_row);
		// And goes back: the same connection.
		s.data.Continue();
		s.Follow();
		CHECK(s.data.WantsHeadset() && !s.Goes());
		s.data.InHeadset(true);
		s.Follow();
		CHECK(s.Shows() && s.data.WantsHeadset() && !s.Goes());
		// The panel over the title leaves it where it is.
		s.data.OpenPanel();
		s.Follow();
		CHECK(s.data.WantsHeadset());
		s.data.Continue();
		s.Follow();
		CHECK(s.data.WantsHeadset() && !s.Goes());
		s.Now(Served::Over(6, RunEnd::Quit, "MADE3"));
		CHECK(!s.data.WantsHeadset() && s.Says(Problem::None) && s.data.State().show == Show::Pages);
	}
	{ // there is none: the window shows it, and it is looked for again when the player comes from the pages, not from the panel
		Served s;
		s.data.MayGoIntoHeadset();
		start(s);
		s.data.NoHeadset();
		s.Follow();
		CHECK(s.Goes() && !s.data.WantsHeadset());
		s.Picture();
		s.session.status.agreed.eyes = true;
		s.Follow();
		CHECK(s.Shows() && !s.data.WantsHeadset() && !s.Goes());
		s.data.OpenPanel();
		s.Follow();
		s.data.Continue();
		s.Follow();
		CHECK(!s.data.WantsHeadset());
		s.data.ShowPages();
		s.Follow();
		s.data.Continue();
		s.Follow();
		CHECK(s.data.WantsHeadset() && !s.Goes());
		s.data.InHeadset(false); // there is one now, and the host has to hear of it
		s.Follow();
		CHECK(s.Goes() && s.session.again);
		s.Picture(true);
		CHECK(s.Shows() && !s.Goes());
		// It is lost: the pages, and the title goes on. Then the window shows it, by a connection that says that there is none.
		s.data.HeadsetGone();
		s.data.OutOfHeadset();
		CHECK(!s.data.WantsHeadset() && s.Follow().show == Show::Pages && !s.data.WantsHeadset() && s.session.status.link == LinkStep::Connected && s.Says(Problem::None));
		s.data.Continue();
		s.Follow();
		CHECK(s.data.WantsHeadset() && !s.Goes());
		s.data.NoHeadset();
		s.Follow();
		CHECK(s.Goes() && s.session.again && !s.data.WantsHeadset());
		s.Picture();
		CHECK(s.Shows() && !s.Goes());
	}
	{ // a title that runs already, by the player's wish; and one that another app has goes the usual way
		Served s(vr(Runs::Running, true));
		s.data.MayGoIntoHeadset();
		s.Follow();
		CHECK(!s.data.WantsHeadset() && !s.Goes());
		s.data.Continue();
		CHECK(!s.Goes() && s.Follow().problem == Problem::None && s.data.WantsHeadset() && !s.Goes());
		s.data.InHeadset(false);
		s.Follow();
		CHECK(s.Goes());
		SystemNow other = vr(Runs::Running, true);
		other.other_app = true;
		Served t(other);
		t.data.MayGoIntoHeadset();
		t.data.Continue();
		CHECK(t.Goes()); // the host says that it is busy
	}
	{ // flat ones, and an app that is no such window
		Served s;
		s.data.MayGoIntoHeadset();
		s.data.Start("MADE3", false, "");
		s.Answer(RunAnswer::Accepted);
		s.Now(Served::Runs(Runs::Loading, 6, "MADE3", true));
		CHECK(s.Goes() && !s.data.WantsHeadset());
		s.Picture();
		CHECK(s.Shows() && !s.data.WantsHeadset());
		s.session.status.agreed.eyes = true; // the service did not know it
		s.Follow();
		CHECK(s.data.WantsHeadset() && !s.Goes());
		Served t;
		start(t);
		CHECK(t.Goes() && !t.data.WantsHeadset());
	}
	{ // without a service both eyes in the pictures say it
		MadeUpSession session;
		MadeUpLibrary library;
		SessionSecret secret;
		PagesData     data(session, library, secret);
		uint64_t      now    = SECOND_US;
		const auto    follow = [&] { data.Follow(session.status, {.width = 1280, .height = 720}, now += 16000); };
		data.MayGoIntoHeadset();
		data.Connect(data.AddSystem("192.0.2.7"));
		follow();
		session.status = {.connection = 1, .link = LinkStep::Connected, .picture = true};
		follow();
		CHECK(!data.WantsHeadset() && data.ShowsTitle());
		session.status.agreed.eyes = true;
		follow();
		CHECK(data.WantsHeadset() && session.status.link == LinkStep::Connected);
		data.InHeadset(true);
		follow();
		CHECK(session.status.link == LinkStep::Connecting && session.again && data.WantsHeadset());
		session.status = {.connection = 2, .link = LinkStep::Connected, .picture = true, .headset = true};
		follow();
		CHECK(data.WantsHeadset() && session.status.link == LinkStep::Connected);
		session.status = {.problem = Problem::Ended};
		follow();
		CHECK(!data.WantsHeadset() && data.State().problem == Problem::Ended);
	}
}

void TheLibrary() {
	using Runs       = RunStep;
	const auto runs  = [](RunStep step, uint32_t run, const char* title, bool takes = false) { return Served::Runs(step, run, title, takes); };
	const auto over  = [](uint32_t run, RunEnd why, const char* title, const char* text = "") { return Served::Over(run, why, title, text); };
	const auto id    = Served::Id;
	{ // nothing runs, and the titles are shown
		Served      s;
		const auto& state = s.data.State();
		CHECK(state.link == LinkStep::Connected && state.has_service && state.may_start && !state.service_away && state.titles_known && state.titles.size() == 3 && state.step == TitleStep::None && state.show == Show::Pages);
		CHECK(state.titles[2].vr && state.titles[0].name == "Name MADE1" && s.session.status.link == LinkStep::None);
		// Started by somebody else: it is shown, also one that is not on the list, and not gone to.
		CHECK(s.Now(runs(Runs::Running, 5, "OTHER", true)).step == TitleStep::Running && !s.Goes() && !s.data.ShowsTitle() && state.show == Show::Pages && state.title == "OTHER" && !s.data.HasTitle() && state.titles.size() == 4 && state.titles[3].name == "There");
		s.data.Continue(); // but by the player's wish
		CHECK(s.data.HasTitle() && s.Goes() && s.Follow().step == TitleStep::Loading && state.link == LinkStep::Connected && !state.title_seen);
		s.Picture();
		CHECK(s.Shows() && s.library.stays && state.title_seen);
		s.data.ShowPages();
		CHECK(s.Follow().show == Show::Pages && s.session.status.link == LinkStep::Connected);
		s.data.Continue();
		s.Follow();
		CHECK(s.Shows() && !s.Goes()); // the same connection
		CHECK(s.Now({.may_start = true}).titles.size() == 3);
	}
	for (const auto& [step, takes, other]: {std::tuple {Runs::Running, true, false}, {Runs::Running, true, true}, {Runs::Running, false, false}, {Runs::Loading, true, false}, {Runs::Loading, false, false}}) {
		SystemNow now = runs(step, 5, "MADE1", takes); // a title runs when the system is picked: it is shown, and not gone to, whatever comes
		now.other_app = other;
		Served s(now);
		CHECK(!s.Goes() && s.data.State().step == (step == Runs::Running ? TitleStep::Running : TitleStep::Loading) && s.data.State().title == "MADE1" && s.data.State().show == Show::Pages && !s.data.State().title_seen);
		s.Now(runs(Runs::Loading, 5, "MADE1", false));
		s.Now(runs(Runs::Running, 5, "MADE1", true));
		CHECK(!s.Goes() && !s.Follow(60 * SECOND_US).title_seen && s.Says(Problem::None));
		s.See();
		CHECK(s.Shows() && s.data.State().title_seen);
		s.data.ShowPages();
		CHECK(s.Follow().title_seen);
		// The same title once more is another run.
		s.Now(over(5, RunEnd::Quit, "MADE1"));
		CHECK(!s.Now(runs(Runs::Running, 6, "MADE1", true)).title_seen && !s.Goes());
	}
	{ // as player 2: the session is told, and it stays so in this run until the player chooses again
		SystemNow now = runs(Runs::Running, 5, "MADE1", true);
		Served      s(now);
		const auto& state = s.data.State();
		CHECK(state.second == SecondPlace::None && state.player == 1);
		now.second = PlaceTwo::InVr;
		CHECK(s.Now(now).second == SecondPlace::VrGame);
		now.second = PlaceTwo::Taken;
		CHECK(s.Now(now).second == SecondPlace::Taken);
		now.second = PlaceTwo::Free;
		CHECK(s.Now(now).second == SecondPlace::Free);
		s.data.Play(2);
		CHECK(s.Goes() && s.session.can.player == 2);
		s.Picture();
		CHECK(s.Shows() && state.player == 2 && s.data.State().title_seen && state.second_is_ours);
		s.data.ShowPages();
		s.Follow();
		s.data.Continue();
		CHECK(s.Follow().player == 2 && s.session.can.player == 2);
		// The other one, while it is seen: no new connection.
		const uint32_t connection = s.session.status.connection;
		s.data.ShowPages();
		s.Follow();
		s.data.Play(1);
		s.Follow();
		CHECK(!state.second_is_ours && s.session.can.player == 1 && state.player == 1 && s.session.status.connection == connection && s.Shows());
		s.data.Play(2);
		s.Follow();
		CHECK(s.session.can.player == 2);
		// Put away by the system, and back.
		s.data.Rest();
		s.Follow();
		s.data.WakeUp();
		s.Arrives(now);
		CHECK(s.Goes() && s.session.can.player == 2);
		s.Picture();
		// Somebody else is player 2 by now: it is said, and the next try can be the other one.
		s.session.status = {.problem = Problem::Busy, .note = {"Player 2 taken"}};
		s.Follow();
		CHECK(s.Says(Problem::Busy, state.problem_title, "Player 2 taken"));
		s.data.DismissProblem();
		s.Follow();
		CHECK(!s.Goes() && state.problem == Problem::None && state.player == 2 && !state.second_is_ours);
		s.data.Play(1);
		CHECK(s.Goes() && s.session.can.player == 1);
		s.Picture();
		// Only to watch: the same connection, and what comes back goes on watching.
		now.watch = true;
		now.second = PlaceTwo::NotOffered; // (nobody has said whether it is one for the headset)
		CHECK(!s.Now(now).watch);
		now.second = PlaceTwo::Free;
		CHECK(s.Now(now).watch && !s.Now(runs(Runs::Running, 5, "MADE1", true)).watch && s.Now(now).watch);
		s.data.Play(0);
		s.Follow();
		CHECK(!s.Goes() && s.session.can.player == 0 && state.player == 0);
		s.data.Rest();
		s.Follow();
		s.data.WakeUp();
		s.Arrives(now);
		CHECK(s.Goes() && s.session.can.player == 0);
		s.Picture();
		// The system says what he has become since: one of his pads has joined. It is his own place, and to go on as that is no new choice.
		s.data.ShowPages();
		s.Follow();
		const uint32_t choice    = s.session.can.choice;
		now.second               = PlaceTwo::Taken;
		s.session.status.player  = 2;
		CHECK(!state.told_player); // (nobody has said it until now)
		CHECK(s.Now(now).player == 2 && state.told_player == 2 && state.second_is_ours && s.session.can.player == 0);
		// In a VR game there is only one, and that is not said: by the service's word, or by the picture for both eyes.
		now.second = PlaceTwo::InVr;
		CHECK(!s.Now(now).told_player);
		now.second                   = PlaceTwo::Taken;
		s.session.status.agreed.eyes = true;
		CHECK(!s.Now(now).told_player);
		s.session.status.agreed.eyes = false;
		CHECK(s.Now(now).told_player == 2);
		s.data.Continue();
		CHECK(s.Follow().player == 2 && s.session.can.player == 0 && s.session.can.choice == choice);
		// To watch again is one, though it was the last one too.
		s.data.ShowPages();
		s.Follow();
		s.data.Play(0);
		s.Follow();
		CHECK(!s.Goes() && s.session.can.player == 0 && s.session.can.choice == choice + 1);
		s.session.status.player = 0;
		now.second              = PlaceTwo::Free;
		CHECK(s.Now(now).player == 0 && state.told_player == 0 && !state.second_is_ours);
		// Made to leave as player 2: the place is nobody's, or somebody else's by now.
		s.data.Play(2);
		s.session.status.player = 2;
		CHECK(s.Follow().second_is_ours);
		s.session.status.player = 0;
		now.second              = PlaceTwo::Taken;
		CHECK(s.Now(now).player == 0 && !state.second_is_ours && s.session.can.player == 2);
		// A system that does not say it: what he has chosen. Without a session it is what he would be again.
		s.session.status.player.reset();
		CHECK(s.Follow().player == 2 && !state.told_player && state.second_is_ours);
		s.session.status = {.problem = Problem::Lost, .player = 0};
		CHECK(s.Follow().player == 2 && !state.told_player && !state.second_is_ours);
		s.data.DismissProblem();
		s.data.Continue();
		s.Follow();
		s.Picture();
		// What is started here is started for player 1.
		s.data.Play(2);
		s.Follow();
		s.data.Start("MADE2", false, "MADE1");
		s.Answer(RunAnswer::Accepted);
		s.Now(runs(Runs::Loading, 6, "MADE2", true));
		CHECK(s.Goes() && s.session.can.player == 1 && state.player == 1);
		s.Picture();
		// So is one of a system that is picked anew.
		s.data.Play(2);
		s.Follow();
		s.PickAnew(now);
		CHECK(!s.Goes() && state.player == 1);
	}
	{ // disconnected: at once, and it stays so
		Served s(runs(Runs::Running, 5, "MADE1", true));
		s.See();
		s.data.OpenPanel();
		CHECK(s.Follow().show == Show::Panel);
		s.data.Disconnect();
		const auto& state = s.data.State();
		CHECK(state.link == LinkStep::None && state.step == TitleStep::None && state.title.empty() && state.show == Show::Pages && !s.data.ShowsTitle());
		s.Follow(60 * SECOND_US);
		s.data.Rest();
		s.Follow();
		s.data.WakeUp();
		CHECK(s.Follow(60 * SECOND_US).link == LinkStep::None && state.problem == Problem::None && s.library.asks.empty());
		CHECK(s.session.status.link == LinkStep::None && s.library.status.link == LinkStep::None);
		s.PickAnew(runs(Runs::Running, 5, "MADE1", true));
		CHECK(!s.Goes() && state.link == LinkStep::Connected && state.show == Show::Pages);
	}
	{ // a system that is left and picked anew: what was seen there is known, and it is not gone to
		Served s(runs(Runs::Running, 5, "MADE1", true));
		s.See();
		s.PickAnew(runs(Runs::Running, 5, "MADE1", true));
		CHECK(!s.Goes() && s.data.State().title_seen && s.data.State().show == Show::Pages);
	}
	// It is lost while it is seen, and the player tries again: he goes on there, if it still runs. Whoever does not, or had left it, does not.
	for (const int what: {0, 1, 2, 3, 4}) {
		Served s(runs(Runs::Running, 5, "MADE1", true));
		s.See();
		if (what == 2) {
			s.data.ShowPages();
			s.Follow();
		}
		s.session.status = {.problem = Problem::Lost};
		s.library.status = {.service = ServiceIs::There, .problem = Problem::Lost};
		CHECK(s.Follow().problem == Problem::Lost && s.Follow(SECOND_US).problem == Problem::Lost);
		s.data.DismissProblem();
		if (what == 1) { // "Back", and later the system
			s.Follow();
			s.PickAnew(runs(Runs::Running, 5, "MADE1", true));
		} else {
			s.data.TryAgain(s.system);
			s.Follow();
			if (what == 4) { // once more, before anybody has answered
				s.library.status = {.service = ServiceIs::NotKnown, .problem = Problem::NotFound};
				CHECK(s.Follow().problem == Problem::NotFound);
				s.data.DismissProblem();
				s.data.TryAgain(s.system);
				s.Follow();
			}
			s.Arrives(runs(Runs::Running, 900, what == 3 ? "MADE2" : "MADE1", true)); // (the service may count anew)
		}
		CHECK(s.Goes() == (what == 0 || what == 4) && s.data.State().link == LinkStep::Connected);
	}
	{ // the title has sent this app away: "Back" is no way to it, also not when it starts itself again
		Served s(runs(Runs::Running, 5, "MADE1", true));
		s.See();
		s.session.status = {.problem = Problem::Ended};
		s.Follow();
		CHECK(s.Follow(4 * SECOND_US).problem == Problem::Lost);
		s.data.DismissProblem();
		s.Now(runs(Runs::Starting, 5, "MADE1"));
		s.Now(runs(Runs::Running, 5, "MADE1", true));
		s.Goes() ? s.Picture() : s.Follow();
		CHECK(!s.data.ShowsTitle() && s.data.State().show == Show::Pages);
	}
	{ // a start, from the first press to the picture
		Served s;
		s.data.Start("MADE2", false, "");
		CHECK(s.library.asks.size() == 1 && s.library.asks[0] == (MadeUpLibrary::Ask {.start = true, .title = id("MADE2")}));
		CHECK(s.Follow().step == TitleStep::Starting && s.data.State().title == "MADE2");
		s.data.Start("MADE1", false, "");
		s.data.Start("MADE1", false, "MADE2");
		CHECK(s.library.asks.size() == 1);
		s.Now(runs(Runs::Starting, 6, "MADE2")); // before the answer
		CHECK(s.Answer(RunAnswer::Accepted).step == TitleStep::Starting && !s.Goes());
		CHECK(s.Now(runs(Runs::Loading, 6, "MADE2")).step == TitleStep::Loading && !s.Goes());
		s.Now(runs(Runs::Loading, 6, "MADE2", true));
		CHECK(s.Goes() && !s.session.again);
		s.Picture();
		CHECK(s.Shows());
		// It starts itself again. What Now says in that moment may be old, and nobody is sent to a title that is ending.
		s.session.status = {.problem = Problem::Ended, .note = {}};
		CHECK(s.Follow().problem == Problem::None && !s.Goes() && !s.data.ShowsTitle());
		CHECK(s.Now(runs(Runs::Starting, 6, "MADE2")).step == TitleStep::Starting && !s.Goes());
		s.Follow(10 * SECOND_US);
		CHECK(s.Says(Problem::None));
		s.Now(runs(Runs::Loading, 6, "MADE2", true));
		CHECK(s.Goes() && s.session.again);
		s.Picture();
		CHECK(s.Shows());
		// The same while the player looks at the pages: he stays there.
		s.data.ShowPages();
		s.session.status = {.problem = Problem::Ended};
		s.Follow();
		s.Now(runs(Runs::Starting, 6, "MADE2"));
		s.Now(runs(Runs::Running, 6, "MADE2", true));
		CHECK(s.Goes() && s.Picture().show == Show::Pages);
	}
	for (const bool in_vr: {false, true}) {
		Served s;
		s.data.Start("MADE3", in_vr, "");
		CHECK(s.library.asks[0].on == (in_vr ? PlayOn::InHeadset : PlayOn::OnScreen));
	}
	for (const auto& [what, text, note]: {std::tuple {RunAnswer::NotAllowed, "", "Not allowed"}, {RunAnswer::NotListed, "", "Not listed"}, {RunAnswer::OtherRun, "", "Another game runs"}, {RunAnswer::NotYet, "", "Not yet"},
	                                      {RunAnswer::NoFiles, "", "Files missing"}, {RunAnswer::NoScreen, "", "Nobody signed in"}, {RunAnswer::Failed, "", ""}, {RunAnswer::Failed, "Disk full", "Disk full"}}) {
		Served s;
		s.data.Start("MADE2", false, "");
		s.Answer(what, text);
		CHECK(s.Says(Problem::NotStarted, "Name MADE2", note) && s.data.State().step == TitleStep::None && s.data.State().link == LinkStep::Connected);
		s.data.DismissProblem();
		CHECK(s.Follow().problem == Problem::None && s.data.State().link == LinkStep::Connected);
		s.data.Start("MADE1", false, "");
		CHECK(s.library.asks.size() == 2);
	}
	{ // it runs, and can only be seen at the system: said once to who has started it. It is closed from the library as any other
		const auto alone = [&](RunStep step, uint32_t run) {
			SystemNow now = runs(step, run, "MADE2");
			now.alone     = true;
			return now;
		};
		Served s;
		s.data.Start("MADE2", false, "");
		s.Answer(RunAnswer::Accepted);
		s.Now(runs(Runs::Starting, 6, "MADE2"));
		CHECK(!s.data.State().tv_only);
		s.Now(alone(Runs::Running, 6));
		CHECK(s.Says(Problem::TvOnly, "Name MADE2") && !s.Goes() && s.data.State().tv_only && s.data.State().show == Show::Pages);
		s.data.DismissProblem();
		s.Follow(60 * SECOND_US);
		CHECK(s.Says(Problem::None) && !s.Goes() && s.data.State().step == TitleStep::Running && s.data.State().title == "MADE2");
		s.data.CloseTitle("MADE2");
		CHECK(s.library.asks.size() == 2 && s.library.asks[1] == (MadeUpLibrary::Ask {.run = 6}));
		s.Answer(RunAnswer::Accepted);
		CHECK(s.Now(alone(Runs::Closing, 6)).step == TitleStep::Closing);
		s.Now(over(7, RunEnd::Asked, "MADE2"));
		CHECK(s.Says(Problem::None) && s.data.State().step == TitleStep::None && !s.data.State().tv_only);
		// Somebody has started it there: nothing is said, and nobody is taken to it.
		Served t(alone(Runs::Running, 5));
		CHECK(t.Says(Problem::None) && !t.Goes() && t.data.State().tv_only && t.data.State().show == Show::Pages);
		// Closed here while it still started: nothing is said either.
		Served u;
		u.data.Start("MADE2", false, "");
		u.Answer(RunAnswer::Accepted);
		u.Now(runs(Runs::Starting, 6, "MADE2"));
		u.data.CloseTitle("MADE2");
		u.Answer(RunAnswer::Accepted);
		u.Now(alone(Runs::Closing, 6));
		CHECK(u.Says(Problem::None) && !u.Goes());
	}
	{ // somebody at the system was quicker, with another title
		Served s;
		s.data.Start("MADE2", false, "");
		s.Answer(RunAnswer::Accepted);
		s.Now(runs(Runs::Starting, 6, "MADE2"));
		SystemNow other = runs(Runs::Running, 7, "MADE1", true);
		other.last      = {6, RunEnd::NotStarted, id("MADE2"), MadeUpLibrary::Words("Another game")};
		s.Now(other);
		CHECK(s.Says(Problem::NotStarted, "Name MADE2", "Another game") && !s.Goes() && s.data.State().title == "MADE1" && s.data.State().step == TitleStep::Running);
		// The same, and it was all over before this app has heard anything.
		Served t;
		t.data.Start("MADE2", false, "");
		t.library.status.now = other;
		t.Answer(RunAnswer::Accepted);
		CHECK(t.Says(Problem::NotStarted, "Name MADE2", "Another game") && !t.Goes());
	}
	{ // nobody answers; and the connection goes with the question
		Served s;
		s.data.Start("MADE2", false, "");
		s.Follow();
		CHECK(s.Follow(9 * SECOND_US).problem == Problem::None);
		s.Follow(2 * SECOND_US);
		CHECK(s.Says(Problem::NotStarted, "Name MADE2", "No answer"));
		for (const bool arrived: {false, true}) {
			Served t;
			t.data.Start("MADE2", false, "");
			t.library.status.link = LinkStep::Connecting;
			t.Follow();
			CHECK(t.data.State().problem == Problem::None && t.data.State().service_away);
			t.library.status.link = LinkStep::Connected;
			t.Now(arrived ? runs(Runs::Loading, 6, "MADE2", true) : SystemNow {.may_start = true});
			CHECK(arrived ? t.Goes() && t.Says(Problem::None) : t.Says(Problem::NotStarted, "Name MADE2", "Connection lost"));
		}
	}
	// How a title ends that was seen, and what is said. When the player has ended it, here or there, he knows.
	for (const auto& [why, problem, note]: {std::tuple {RunEnd::Unknown, Problem::Ended, ""}, {RunEnd::Quit, Problem::None, ""}, {RunEnd::Asked, Problem::TitleClosed, ""}, {RunEnd::Crashed, Problem::TitleCrashed, ""},
	                                        {RunEnd::OutOfMemory, Problem::Ended, "Out of memory"}, {RunEnd::NotStarted, Problem::NotStarted, ""}, {RunEnd::Stopped, Problem::TitleStopped, ""}}) {
		for (const bool session_first: {false, true}) {
			Served s(runs(Runs::Running, 5, "OTHER", true));
			s.See();
			if (session_first) {
				s.session.status = {.problem = Problem::Ended};
				CHECK(s.Follow().problem == Problem::None);
			}
			s.Now(over(5, why, "OTHER"));
			CHECK(s.Says(problem, problem != Problem::None ? "There" : "", note) && s.data.State().show == Show::Pages && !s.data.ShowsTitle() && s.session.status.link == LinkStep::None && s.data.State().link == LinkStep::Connected && s.data.State().step == TitleStep::None);
			s.data.DismissProblem();
			CHECK(s.Follow(5 * SECOND_US).problem == Problem::None && s.data.State().link == LinkStep::Connected);
			CHECK(s.Now(over(5, why, "OTHER", "x")).problem == Problem::None); // once
		}
		Served closed(runs(Runs::Running, 5, "MADE1", true));
		closed.See();
		closed.data.CloseTitle("MADE2"); // not the one that runs
		CHECK(closed.library.asks.empty());
		closed.data.CloseTitle("MADE1");
		CHECK(closed.library.asks.size() == 1 && closed.library.asks[0] == (MadeUpLibrary::Ask {.run = 5}));
		closed.Answer(RunAnswer::Accepted);
		CHECK(closed.Now(runs(Runs::Closing, 5, "MADE1")).step == TitleStep::Closing);
		closed.Now(over(5, why, "MADE1"));
		CHECK(why == RunEnd::Asked || why == RunEnd::Stopped ? closed.Says(Problem::None) : closed.data.State().problem == problem);
		Served stranger; // one that was neither started nor seen here
		stranger.Now(runs(Runs::Running, 5, "MADE1", true));
		CHECK(stranger.Now(over(5, why, "MADE1")).problem == Problem::None);
	}
	{ // the player quits it, and the host takes its time to say so: what was said meanwhile was wrong
		Served s(runs(Runs::Running, 5, "MADE1", true));
		s.See();
		s.session.status = {.problem = Problem::Ended};
		s.Follow();
		CHECK(s.Follow(4 * SECOND_US).problem == Problem::Lost);
		CHECK(s.Now(over(5, RunEnd::Quit, "MADE1")).problem == Problem::None && s.data.State().show == Show::Pages && s.data.State().link == LinkStep::Connected);
	}
	{ // it is never said, for the next one runs already: that is not known to be the player's
		Served s(runs(Runs::Running, 5, "MADE1", true));
		s.See();
		s.session.status = {.problem = Problem::Ended};
		s.Now(runs(Runs::Running, 6, "MADE2", true));
		s.Follow(4 * SECOND_US);
		CHECK(s.Says(Problem::Ended, "Name MADE1"));
	}
	{ // this app was sent away, and the title goes on
		Served s(runs(Runs::Running, 5, "MADE1", true));
		s.See();
		s.session.status = {.problem = Problem::Ended, .note = {'N', 'o'}};
		s.Follow();
		CHECK(s.Follow(2 * SECOND_US).problem == Problem::None && !s.Goes() && s.data.State().step == TitleStep::Running && s.data.State().show == Show::Pages);
		s.Follow(2 * SECOND_US);
		CHECK(s.data.State().problem == Problem::Lost && s.data.State().problem_note == "No" && !s.Goes());
		s.data.DismissProblem();
		s.data.Continue();
		CHECK(s.Goes());
	}
	{ // the service goes and comes back while a title is seen: it counts anew, and the title is the same
		Served s(runs(Runs::Running, 5, "MADE1", true));
		s.See();
		s.library.status.link = LinkStep::Connecting;
		CHECK(s.Follow(5 * SECOND_US).service_away && s.data.State().link == LinkStep::Connected && s.Says(Problem::None));
		s.Picture();
		CHECK(s.Shows() && s.library.stays);
		s.data.CloseTitle("MADE1");
		CHECK(s.library.asks.empty() && s.Follow().problem == Problem::NotClosed && s.data.State().problem_note == "Connection lost");
		s.data.DismissProblem();
		const uint32_t connection = s.session.status.connection;
		s.library.status.link     = LinkStep::Connected;
		s.Now(runs(Runs::Running, 900, "MADE1", true));
		CHECK(s.Shows() && !s.data.State().service_away && s.session.status.connection == connection);
		s.Now(over(900, RunEnd::Crashed, "MADE1"));
		CHECK(s.Says(Problem::TitleCrashed, "Name MADE1"));
	}
	{ // both are lost: that is said after a while, and only once the library gives up it is over
		Served s(runs(Runs::Running, 5, "MADE1", true));
		s.See();
		s.library.status.link = LinkStep::Connecting;
		s.session.status      = {.link = LinkStep::Connecting, .picture = true};
		CHECK(s.Follow(SECOND_US).link == LinkStep::Connected && s.Shows());
		CHECK(s.Follow(2 * SECOND_US).link == LinkStep::Connecting && !s.data.ShowsTitle());
		s.session.status        = {.problem = Problem::Lost};
		s.library.status        = {.service = ServiceIs::There, .problem = Problem::Lost};
		CHECK(s.Follow().link == LinkStep::None && s.data.State().problem == Problem::Lost);
		s.data.DismissProblem();
		CHECK(s.Follow().problem == Problem::None && s.data.State().link == LinkStep::None && s.data.State().titles.empty());
	}
	{ // another title in place of the one that runs
		Served s(runs(Runs::Running, 5, "MADE1", true));
		s.See();
		s.data.Start("MADE2", false, "MADE3"); // that one is gone by now
		CHECK(s.library.asks.empty());
		s.data.Start("MADE2", false, "MADE1");
		CHECK(s.library.asks.size() == 1 && s.library.asks[0].run == 5);
		s.Answer(RunAnswer::Accepted);
		CHECK(s.Now(runs(Runs::Closing, 5, "MADE1")).step == TitleStep::Closing);
		s.Now(runs(Runs::Starting, 6, "MADE2"));
		CHECK(s.session.status.link == LinkStep::None && s.Says(Problem::None) && s.data.State().title == "MADE2");
		s.Now(runs(Runs::Loading, 6, "MADE2", true));
		CHECK(s.Goes());
		s.Picture();
		CHECK(s.Shows() && s.Follow(5 * SECOND_US).problem == Problem::None);
		// The one before does not answer: the start is off, and that one is asked about.
		s.data.Start("MADE1", false, "MADE2");
		s.Answer(RunAnswer::Accepted);
		s.Now(runs(Runs::Closing, 6, "MADE2"));
		CHECK(s.Now(runs(Runs::NoAnswer, 6, "MADE2")).step == TitleStep::NoAnswer && s.Says(Problem::None));
		const size_t asks = s.library.asks.size();
		s.data.WaitLonger();
		CHECK(s.library.asks.size() == asks + 1 && s.library.asks.back() == (MadeUpLibrary::Ask {.run = 6}) && s.Follow().step == TitleStep::Closing);
		s.Answer(RunAnswer::Accepted);
		s.Now(runs(Runs::Closing, 6, "MADE2"));
		CHECK(s.Now(runs(Runs::NoAnswer, 6, "MADE2")).step == TitleStep::NoAnswer); // asked once more
		s.data.EndTitle("MADE1");
		CHECK(s.library.asks.size() == asks + 1);
		s.data.EndTitle("MADE2");
		CHECK(s.library.asks.back() == (MadeUpLibrary::Ask {.run = 6, .outside = true}) && s.Follow().step == TitleStep::Closing);
		s.Answer(RunAnswer::Accepted);
		CHECK(s.Now(over(6, RunEnd::Stopped, "MADE2")).problem == Problem::None);
		// It cannot be closed.
		s.Now(runs(Runs::Running, 8, "MADE2", true));
		s.data.CloseTitle("MADE2");
		s.Answer(RunAnswer::NotAllowed);
		CHECK(s.Says(Problem::NotClosed, "Name MADE2", "Not allowed"));
	}
	{ // a start that takes more than two minutes: to wait is to say nothing
		Served s;
		s.data.Start("MADE2", false, "");
		s.Answer(RunAnswer::Accepted);
		s.Now(runs(Runs::Starting, 6, "MADE2"));
		CHECK(s.Now(runs(Runs::NoAnswer, 6, "MADE2")).step == TitleStep::NoAnswer);
		s.data.WaitLonger();
		CHECK(s.library.asks.size() == 1 && s.Follow(60 * SECOND_US).step == TitleStep::Starting);
		s.Now(runs(Runs::Loading, 6, "MADE2", true));
		CHECK(s.Goes());
	}
	{ // switched off: both ends are told, and once is enough
		Served s(runs(Runs::Running, 5, "MADE1", true));
		s.See();
		s.library.status = {.service = ServiceIs::There, .problem = Problem::Lost, .note = {'O', 'f', 'f'}, .now = runs(Runs::Running, 5, "MADE1", true), .titles = 1};
		CHECK(s.Follow().problem == Problem::None); // as long as the title is seen
		s.session.status = {.problem = Problem::Ended};
		CHECK(s.Follow().problem == Problem::Lost && s.data.State().problem_note == "Off" && s.Follow(5 * SECOND_US).link == LinkStep::None);
		s.data.DismissProblem();
		CHECK(s.Follow().problem == Problem::None);
	}
	for (const int what: {0, 1, 2, 3, 4, 5}) { // put away and taken up again
		const bool seen = what != 0; // and not only there; 2: left for the pages; 3: another one runs then; 4: it is loading then; 5: put away twice
		Served     s(runs(Runs::Running, 5, "MADE1", true));
		seen ? s.See() : s.Follow();
		if (what == 2) {
			s.data.ShowPages();
			s.Follow();
		}
		s.data.Rest();
		CHECK(s.session.status.link == LinkStep::None && s.library.status.link == LinkStep::None);
		s.Follow(60 * SECOND_US);
		s.data.WakeUp();
		CHECK(s.library.again);
		s.Follow();
		if (what == 5) {
			s.data.Rest();
			s.Follow();
			s.data.WakeUp();
			s.Follow();
		}
		s.Arrives(runs(what == 4 ? Runs::Loading : Runs::Running, 5, what == 3 ? "MADE2" : "MADE1", what != 4));
		if (what == 4) {
			CHECK(!s.Goes());
			s.Now(runs(Runs::Loading, 5, "MADE1", true));
		}
		const bool goes = seen && what != 2 && what != 3;
		CHECK(s.Goes() == goes && (!goes || s.session.again) && s.data.State().link == LinkStep::Connected);
	}
	for (const bool left: {false, true}) { // there was no service, the title was seen all the same, and when the app is taken up again there is one
		Served s;
		s.library.missing = true;
		s.data.Connect(s.system);
		s.Follow();
		CHECK(s.Goes() && s.Picture().title_seen && s.Shows());
		for (const bool there: {false, true}) {
			if (left && there) {
				s.data.ShowPages();
				s.Follow();
			}
			s.data.Rest();
			s.Follow(SECOND_US);
			s.library.missing = !there;
			s.data.WakeUp();
			s.Follow();
			CHECK(s.Goes() == !there);
			there ? s.Arrives(runs(Runs::Running, 5, "MADE1", true)) : static_cast<void>(s.Picture());
		}
		CHECK(s.Goes() == !left);
	}
	{ // put away while a title starts that was started here
		Served s;
		s.data.Start("MADE2", false, "");
		s.Answer(RunAnswer::Accepted);
		s.Now(runs(Runs::Starting, 6, "MADE2"));
		s.data.Rest();
		s.Follow(SECOND_US);
		s.data.WakeUp();
		s.Follow();
		s.Arrives(runs(Runs::Starting, 6, "MADE2"));
		CHECK(!s.Goes());
		s.Now(runs(Runs::Loading, 6, "MADE2", true));
		CHECK(s.Goes());
	}
}

// The PS VR2's panel, to be compared while a title plays: by a file that comes and goes, for whoever has asked for that.
void ThePanel() {
	constexpr bool USUAL  = true; // without a word
	const auto     folder = std::filesystem::temp_directory_path() / ("kytylink-panel-" + std::to_string(NowUs()));
	const auto     file   = folder / "panel";
	std::filesystem::create_directories(folder);
	const auto  put    = [&](const char* text) { std::ofstream(file, std::ios::binary) << text; };
	const auto  sets   = [](const char* to) { SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_PANEL", to, true); };
	PanelSwitch panel;
	uint64_t    second = 0;
	const auto  is     = [&] { return panel.Is(second += SECOND_US); };
	for (const char* const text: {"0", "1", "5"}) { // nobody has asked for it
		put(text);
		panel.Begin(folder);
		CHECK(!panel.ByFile() && is() == USUAL);
	}
	sets("1");
	panel.Begin(folder);
	CHECK(!panel.ByFile() && is());
	sets("0");
	panel.Begin(folder);
	CHECK(!panel.ByFile() && !is());

	sets("file");
	panel.Begin({});
	CHECK(!panel.ByFile() && is() == USUAL);
	std::filesystem::remove(file);
	panel.Begin(folder);
	CHECK(panel.ByFile() && is() == USUAL);
	put("1\n");
	CHECK(panel.Is(second + SECOND_US - 1) == USUAL && is()); // (looked at once a second)
	put("0");
	CHECK(!is());
	put("5\r\n");
	CHECK(panel.Is(20 * SECOND_US) && panel.Is(24 * SECOND_US) && !panel.Is(25 * SECOND_US) && !panel.Is(29 * SECOND_US) && panel.Is(30 * SECOND_US));
	second = 40 * SECOND_US;
	// What says nothing, whatever was there before it.
	for (const char* const odd: {"", "\n", "yes", "-1", "61", "1 2", "99999999999999999"}) {
		CHECK(!PanelSwitch::Read(odd));
		for (const char* const before: {"0", "1"}) {
			put(before);
			CHECK(is() == (*before == '1'));
			put(odd);
			CHECK(is() == USUAL);
		}
	}
	const auto says_nothing = [&](const char* what) {
		const uint64_t from  = NowUs();
		const bool     usual = is() == USUAL;
		usual ? void() : static_cast<void>(std::printf("%s says something\n", what));
		return usual && NowUs() - from < SECOND_US / 2; // and nobody waits for it
	};
	std::filesystem::remove(file);
	CHECK(says_nothing("no file"));
	std::filesystem::create_directory(file);
	CHECK(says_nothing("a folder"));
	std::filesystem::remove(file);
#ifndef _WIN32
	for (const char* const other: {"0", "1"}) { // where it leads to there is a word
		std::ofstream(folder / "other", std::ios::binary) << other;
		std::filesystem::create_symlink(folder / "other", file);
		CHECK(says_nothing("a link"));
		std::filesystem::remove(file);
	}
	CHECK(mkfifo(file.c_str(), 0600) == 0 && says_nothing("a pipe that nobody writes into"));
#endif
	SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_PANEL");
	std::filesystem::remove_all(folder);
}

// What was set is there again at the next start.
void TheSettings() {
	const auto folder = std::filesystem::temp_directory_path() / ("kytylink-settings-" + std::to_string(NowUs()));
	const auto file   = folder / "settings";
	std::filesystem::create_directories(folder);
	SettingsFile kept;
	Settings     now;
	const auto   same = [](const Settings& a, const Settings& b) { return SettingsFile::Text(a) == SettingsFile::Text(b); };
	kept.Open(file, now);
	CHECK(same(now, {}) && kept.Keep(now, SECOND_US) && !std::filesystem::exists(file)); // nothing was changed
	const Settings all {.controllers = Controllers::SteamInput, .swaps_buttons = true, .pads_behind = true, .one_trackpad = true, .gyro = GyroAim::Player, .gyro_hand = GyroHand::Left, .click = 25, .picture = {2560, 1440}, .eyes = false, .hdr = false, .full_colour = false, .frame_rate = 40, .most_mbit = 200, .brightness = -4, .vr_brightness = 2, .tone = ToneStyle::Highlights, .pacing = FramePacing::Off};
	CHECK(kept.Keep(all, 2 * SECOND_US) && !std::filesystem::exists(file) && kept.Keep(all, 4 * SECOND_US) && std::filesystem::exists(file));
	Settings     again;
	SettingsFile next;
	next.Open(file, again);
	CHECK(same(again, all) && again.swaps_buttons && again.pads_behind && again.one_trackpad && again.gyro == GyroAim::Player && again.gyro_hand == GyroHand::Left && again.click == 25 && !Settings().swaps_buttons && !Settings().pads_behind && again.frame_rate == 40 && again.most_mbit == 200 && again.brightness == -4 && again.vr_brightness == 2 && again.tone == ToneStyle::Highlights && again.pacing == FramePacing::Off && again.pacing_chosen && Settings().pacing == FramePacing::Even && again.picture.height == 1440 && !again.hdr && !again.full_colour && Settings().full_colour);
	// Gyro aim: a file from before it, or one with a number that this version does not know, has Yaw.
	const auto gyro = [](const std::string& text) { return SettingsFile::Read(text).gyro; };
	CHECK(gyro("") == GyroAim::Yaw && gyro("one-trackpad 1\ntrackpad-click 25\n") == GyroAim::Yaw && gyro("gyro-aim 3\n") == GyroAim::Yaw && gyro("gyro-aim -1\n") == GyroAim::Yaw);
	for (const GyroAim is: {GyroAim::Yaw, GyroAim::Player, GyroAim::Roll}) {
		CHECK(gyro(SettingsFile::Text({.gyro = is})) == is);
	}
	// Where the emulator's figures were put: a line that says what cannot be is none.
	const Settings placed {.figures = {.hand = Pose {{0, 0.6f, 0, 0.8f}, {-0.05f, 0.1f, 0.0123f}}}};
	const auto     figures = [](const std::string& text) { return SettingsFile::Read(text).figures; };
	CHECK(figures(SettingsFile::Text(placed)) == placed.figures && figures(SettingsFile::Text({})) == FigurePlaces {} && SettingsFile::Text({}).find("figures") == std::string::npos);
	CHECK(figures("figures-on-sleeve 0 0 1000 0 0 0 10000\r\n").sleeve == Pose({{0, 0, 0, 1}, {0, 0, 0.1f}}));
	for (const char* bad: {"", " 1", " 0 0 1000 0 0 0", " 0 0 1000 0 0 0 5000", " 0 0 9000 0 0 0 10000", " 0 0 1000 0 0 0 10000 1", " 0 0 x 0 0 0 10000", " 0 0 99999999999999999999 0 0 0 10000"}) {
		CHECK(figures(std::string("figures-at-hand") + bad + "\n") == FigurePlaces {});
	}
	const auto hand = [](const std::string& text) { return SettingsFile::Read(text).gyro_hand; };
	CHECK(hand("") == GyroHand::Right && hand("gyro-hand 2\n") == GyroHand::Right && hand("gyro-hand 1\n") == GyroHand::Left && hand(SettingsFile::Text({})) == GyroHand::Right);
	// What nobody chose is not in the file: a later version may begin with another one. What somebody chose is, and stays.
	CHECK(SettingsFile::Text({.hdr = false}).find("frame-pacing") == std::string::npos && !SettingsFile::Read(SettingsFile::Text({.hdr = false})).pacing_chosen);
	CHECK(SettingsFile::Text({.pacing_chosen = true}).find("frame-pacing 2\n") != std::string::npos && SettingsFile::Read("frame-pacing 0\n").pacing_chosen && SettingsFile::Read("frame-pacing 0\n").pacing == FramePacing::Off && SettingsFile::Text(SettingsFile::Read("frame-pacing 0\n")).find("frame-pacing 0\n") != std::string::npos);
	again.brightness = 3;
	CHECK(next.Keep(again, 5 * SECOND_US));
	next.Close(); // before its time was up
	Settings last;
	kept.Open(file, last);
	CHECK(last.brightness == 3);
	kept.Close();
	CHECK(SettingsFile::Read("brightness 5\n").vr_brightness == 0); // (a file of before)
	// What cannot be is as if it were not there.
	const Settings odd = SettingsFile::Read("frame-rate 50\nframe-rate -30\nmbit 77\nbrightness 6\nvr-brightness -6\ntone 9\nhdr 2\nfull-colour 7\nframe-pacing 3\nswap-buttons 2\ncontrollers-in-background 2\nwidth 1280\nsteam-input yes\n\nwhat 5\nbrightness\nmbit -50\none-trackpad 2\ntrackpad-click 60\ntrackpad-click -25\neyes 0");
	CHECK(same(odd, {.eyes = false}) && odd.picture.width == 0);
	CHECK(same(SettingsFile::Read(std::string("tone 1\r\nmbit 50\r\n\0\xff", 20)), {.most_mbit = 50, .tone = ToneStyle::Highlights}));
	// (Where the package begins with a bitrate of its own: bitrate-tests.cpp.)
	CHECK(SettingsFile::Read(SettingsFile::Text({.most_mbit = 0})).most_mbit == 0 && SettingsFile::Read("hdr 1\n").most_mbit == KYTYLINK_USUAL_MBIT);
	// What is not there in a headset: how the window opens, the sound behind others, and the sign.
	const Settings window = SettingsFile::Read(SettingsFile::Text({.fullscreen = true, .mute_behind = true, .warns = false}));
	const Settings wrong  = SettingsFile::Read("full-screen 2\nmute-in-background 2\nconnection-warning 2\n");
	CHECK(window.fullscreen && window.mute_behind && !window.warns && !wrong.fullscreen && !wrong.mute_behind && wrong.warns);
	// Whether it looks for a newer version: a file from before that says nothing of it, and then it does.
	CHECK(SettingsFile::Read("hdr 1\n").looks_for_updates && SettingsFile::Read("update-check 2\n").looks_for_updates && !SettingsFile::Read(SettingsFile::Text({.looks_for_updates = false})).looks_for_updates);
	// One that is there and cannot be read may have said no: then it does not, in that run. One that is not there has said nothing.
	{
		std::ofstream(file, std::ios::binary | std::ios::trunc) << "update-check 0\n" << std::string(5000, '\n');
		Settings     unread, none;
		SettingsFile opened;
		opened.Open(file, unread);
		opened.Open(folder / "nowhere", none);
		CHECK(!unread.looks_for_updates && unread.hdr == Settings().hdr && none.looks_for_updates);
	}
	// Whether the player has chosen how the window opens. A file of 0.1.0 has "Off" there also when nobody has.
	const auto chosen = [](const char* text) { return SettingsFile::Read(text).fullscreen_chosen; };
	CHECK(!chosen("") && !chosen("full-screen 0\n") && chosen("full-screen 1\n") && chosen("full-screen 0\nfull-screen-chosen 1\n") && !chosen("full-screen 0\nfull-screen-chosen 2\n"));
	for (const bool is: {false, true}) {
		const Settings kept_so = SettingsFile::Read(SettingsFile::Text({.fullscreen = is, .fullscreen_chosen = true}));
		CHECK(kept_so.fullscreen == is && kept_so.fullscreen_chosen);
	}
	CHECK(SettingsFile::Text({}).find("full-screen 0\n") != std::string::npos && SettingsFile::Text({}).find("chosen") == std::string::npos);
	std::filesystem::remove_all(folder);
}

// A picture with a hole that is mended at some time, or is not.
class HoleFeed final: public PlayerFeed {
public:
	uint64_t      mended_at = 0;
	bool          holds     = false; // it is whole and waits for its time
	PictureToShow picture   = {.number = 1};

	bool Wait(uint64_t until_us) override {
		Sleeper sleeper;
		return sleeper.Until(std::min(until_us, mended_at)) >= mended_at;
	}
	[[nodiscard]] bool Holds() const override { return holds; }
	const PictureToShow* TakePicture(uint64_t now_us, uint64_t next_us) override {
		if (holds) {
			return nullptr;
		}
		picture.missing = now_us >= mended_at ? 0 : 1;
		return picture.missing == 0 || next_us >= now_us + 10000 ? &picture : nullptr; // when it is asked for again soon, there is time
	}
	void Shown(uint32_t, uint64_t) override {}
	bool TakeOverlay(std::span<uint8_t>, OverlayChange&) override { return false; }
	void TakeOverlayAgain() override {}
	bool TakeSound(uint64_t, SoundToPlay&) override { return false; }
};

void TheFeed() {
	HoleFeed   from;
	WindowFeed feed(from);
	uint64_t   now  = NowUs();
	from.mended_at  = now + 1500;
	const auto* got = feed.TakePicture(now, now + 16667);
	CHECK(got != nullptr && got->missing == 0);
	now            = NowUs();
	from.mended_at = NEVER;
	got            = feed.TakePicture(now, now + 16667);
	CHECK(got != nullptr && got->missing == 1 && NowUs() >= now + 4000);
	CHECK(feed.All().taken == 2 && feed.All().holes == 1);
	from.holds = true; // for that one the window does not wait here
	now        = NowUs();
	CHECK(feed.TakePicture(now, now + 16667) == nullptr && feed.Holds() && NowUs() < now + 3000);
}

// A pad that is not there.
class VirtualPad {
public:
	VirtualPad() {
		SDL_VirtualJoystickDesc desc;
		SDL_INIT_INTERFACE(&desc);
		desc.type       = SDL_JOYSTICK_TYPE_GAMEPAD;
		desc.vendor_id  = 0x045e;
		desc.product_id = 0x0b12;
		desc.naxes      = SDL_GAMEPAD_AXIS_COUNT;
		desc.nbuttons   = SDL_GAMEPAD_BUTTON_COUNT;
		desc.name       = "Made-up pad";
		desc.userdata   = this;
		desc.Rumble     = [](void* self, Uint16 low, Uint16 /*high*/) { // the pads' thread
			auto& pad = *static_cast<VirtualPad*>(self);
			if ((pad.motor.exchange(low) != 0) != (low != 0)) {
				pad.turned_us = NowUs();
				pad.turns++;
			}
			return true;
		};
		m_id  = SDL_AttachVirtualJoystick(&desc);
		m_joy = SDL_OpenJoystick(m_id);
		CHECK(m_id != 0 && m_joy != nullptr);
	}
	~VirtualPad() {
		SDL_CloseJoystick(m_joy);
		SDL_DetachVirtualJoystick(m_id);
	}
	VirtualPad(const VirtualPad&)            = delete;
	VirtualPad& operator=(const VirtualPad&) = delete;

	void Set(SDL_GamepadButton b, bool down) const {
		SDL_SetJoystickVirtualButton(m_joy, b, down);
		SDL_UpdateJoysticks();
	}

	std::atomic<uint16_t> motor     = 0;
	std::atomic<uint64_t> turned_us = 0;
	std::atomic<uint32_t> turns     = 0; // on and off

private:
	SDL_JoystickID m_id  = 0;
	SDL_Joystick*  m_joy = nullptr;
};

Options Hidden(const std::string& address, const std::string& secret) {
	Options o;
	o.connect = address;
	o.secret  = secret;
	o.hidden  = true;
	o.width   = 640;
	o.height  = 360;
	o.picture_width  = 1920; // without a window it would be the memory's size
	o.picture_height = 1080;
	return o;
}

// A folder for the app that has these settings in it.
class OwnFolder {
public:
	explicit OwnFolder(const Settings& settings): path(std::filesystem::temp_directory_path() / ("kytylink-own-" + std::to_string(NowUs()))) {
		std::filesystem::create_directories(path);
		SettingsFile file;
		Settings     before;
		file.Open(path / "settings", before);
		CHECK(file.Keep(settings, SECOND_US));
		file.Close();
	}
	~OwnFolder() {
		std::error_code ignored;
		std::filesystem::remove_all(path, ignored);
	}
	OwnFolder(const OwnFolder&)            = delete;
	OwnFolder& operator=(const OwnFolder&) = delete;

	const std::filesystem::path path;
};

void PushKey(SDL_Scancode key) {
	for (const bool down: {true, false}) {
		SDL_Event e    = {};
		e.type         = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
		e.key.scancode = key;
		e.key.key      = SDL_GetKeyFromScancode(key, SDL_KMOD_NONE, true);
		e.key.down     = down;
		SDL_PushEvent(&e);
	}
}

// The app, and beside it a host with a title that is really coded. Both are stepped in one thread.
class Stage {
public:
	AppWindow   window;
	HostSession host;
	HostPad     pad; // the app's only one
	Error       error;
	bool        goes_on = true;
	std::filesystem::path report; // the folder for it; empty: there is none

	static constexpr uint32_t BYTES = 1920 * 1080 / 8; // of a picture

	// `between`: a network that can be made bad.
	explicit Stage(const SessionSecret& secret, Relay* between = nullptr): m_between(between) {
		HostSettings settings;
		if (between != nullptr) {
			CHECK(between->Listen(error));
			settings.datagram_port = between->DatagramPort();
		}
		settings.doors[0] = between != nullptr ? Relay::Host() : Address::Loopback(Family::V4, 0);
		settings.secret   = secret;
		CHECK(host.Begin(settings, {.width = 1920, .height = 1080, .picture_bytes = BYTES, .sound = SoundFormat {.frames = 120}}, error));
		if (between != nullptr) {
			between->Begin(host.Door(0));
		}
	}
	~Stage() {
		m_ends = true;
		if (m_plays.joinable()) {
			m_plays.join();
		}
	}
	Stage(const Stage&)            = delete;
	Stage& operator=(const Stage&) = delete;
	// False: there is no graphics card to test with.
	bool Begin() {
		if (!m_coder.Begin()) {
			return false;
		}
		for (uint32_t i = 0; i < 4; i++) {
			CHECK(m_coder.Make({.width = 1920, .height = 1080}, i, BYTES, m_pictures.emplace_back()));
			CHECK(std::ranges::any_of(m_pictures.back().packets, [](const auto& p) { return p.size() > PIECE_BYTES; })); // that is so with real ones too
		}
		auto options   = Hidden(AddressText(m_between != nullptr ? m_between->Door() : host.Door(0)).data(), SECRET_FILE);
		options.report = report;
		if (!window.Begin(options, error)) {
			std::printf("the window: %s\n", error.Text());
			return false;
		}
		// A title's sound goes on evenly while the app here draws, which takes a tenth of a second when a processor does it.
		m_plays = std::thread([this] {
			static constexpr std::array<uint8_t, 480> PIECE = {};
			Sleeper                                   sleeper;
			for (uint64_t at = NowUs(); !m_ends; at += 2500) {
				sleeper.Until(at);
				host.SendSound(PIECE);
			}
		});
		int             n    = 0;
		SDL_JoystickID* pads = SDL_GetJoysticks(&n);
		SDL_free(pads);
		CHECK(n == 0 && std::strcmp(SDL_GetCurrentAudioDriver(), "dummy") == 0 && window.OnlyVirtualPads()); // nothing real is touched
		return n == 0;
	}

	void Step() {
		goes_on            = goes_on && window.Step(error);
		const uint64_t now = NowUs();
		if (const auto wanted = host.NextPicture(now); sends && wanted.connection != 0) {
			const auto&              made = m_pictures[m_frame % m_pictures.size()];
			std::vector<uint8_t>     bytes;
			std::vector<PacketPlace> places;
			for (const auto& p: made.packets) {
				places.push_back({static_cast<uint32_t>(bytes.size()), static_cast<uint32_t>(p.size())});
				bytes.insert(bytes.end(), p.begin(), p.end());
			}
			if (spoils) {
				std::ranges::fill(bytes, uint8_t {0xff});
			}
			auto facts  = made.facts;
			facts.frame = ++m_frame;
			sent += host.SendPicture(now, wanted, facts, {}, {bytes, places, made.coarse}) == PictureSent::Yes ? 1 : 0;
		}
		pad = {};
		for (uint8_t i = 0; i < MAX_PADS && pad.plugged == 0; i++) {
			if (!host.Pads().Look(now, i, pad)) {
				pad = {};
				continue;
			}
			const uint16_t motor = pad.state.IsHeld(PadButton::South) ? 30000 : 0;
			host.Pads().SetEffects(now, i, {.low_motor = motor, .high_motor = motor});
		}
	}
	bool Until(const std::function<bool()>& is_so, uint64_t most_us = 10 * SECOND_US) {
		for (const uint64_t end = NowUs() + most_us; !is_so();) {
			if (NowUs() > end || !goes_on) {
				return false;
			}
			Step();
		}
		return true;
	}
	void For(uint64_t us) {
		Until([] { return false; }, us);
	}
	[[nodiscard]] uint8_t Presses(PadButton b) const { return pad.state.presses[static_cast<size_t>(b)]; }
	[[nodiscard]] bool    IsAt(Page page) const { return !window.ThePages().Alone() && window.ThePages().Where() == page; }

	bool     sends = true;
	bool     spoils = false; // pictures of which nothing can be made
	uint32_t sent  = 0;

private:
	Relay*                     m_between;
	MadeUpCoder                m_coder;
	std::vector<MadeUpPicture> m_pictures;
	uint32_t                   m_frame    = 0;
	std::atomic<bool>          m_ends     = false;
	std::thread                m_plays;
};

// The dot in place of the arrow: where, and how it looks.
void ThePointer() {
	using Place = WindowPlace;
	const auto dot = [](const Place& place, std::string_view wish = "") { return WindowPointer::Choose(place, wish).dot; };
	const auto why = [](const Place& place) { return std::string(WindowPointer::Choose(place, "").why); };
	const Place frame = {.edition = "steamos vr", .desktop = "gamescope", .gamescope = true};
	CHECK(dot(frame) && dot({.edition = "steamos vr", .gamescope = true}) && !why(frame).empty());
	const std::initializer_list<Place> others = {
	    {},                                                                                               // a PC, with whatever headset on it
	    {.edition = "", .desktop = "KDE"},
	    {.edition = "steamos steamdeck", .desktop = "gamescope", .gamescope = true},                      // a screen that is touched, or has a mouse
	    {.edition = "fedora vr", .desktop = "gamescope", .gamescope = true},
	    {.edition = "", .desktop = "gamescope", .gamescope = true},
	    {.edition = "steamos vr", .desktop = "KDE", .gamescope = true},                                   // the headset's desktop, in which gamescope's words are still there
	    {.edition = "steamos vr", .desktop = "KDE", .nested = true, .gamescope = true},
	    {.edition = "steamos vr", .desktop = "", .nested = true, .gamescope = true},
	    {.edition = "steamos vr"},                                                                        // nobody knows who shows it
	};
	// Only on a screen, and only where nothing is beside the window: there it opens in full screen. Not in a headset, whose gamescope says the same.
	const auto whole = [](const Place& place) { return place.IsForOneTitle(); };
	CHECK(!whole(frame) && std::ranges::count_if(others, whole) == 3);
	CHECK(whole({.edition = "steamos steamdeck", .desktop = "gamescope", .gamescope = true}) && whole({.edition = "", .gamescope = true}) && !whole({.edition = "steamos steamdeck", .nested = true, .gamescope = true}));
	CHECK(!whole({.edition = "steamos steamdeck", .desktop = "KDE", .gamescope = true})); // gamescope on a desktop, for one title of many
	for (const auto& place: others) {
		CHECK(!dot(place) && dot(place, "dot") && !dot(place, "round"));
	}
	CHECK(!dot(frame, "arrow") && why({}).empty() && !why({.edition = "steamos vr"}).empty());
	CHECK(ThisSystem::Edition() == "steamos vr" || !dot({.edition = ThisSystem::Edition(), .desktop = "gamescope", .gamescope = true}));

	// By the window's scale, and always even.
	CHECK(WindowPointer::SizeFor(1) == 32 && WindowPointer::SizeFor(2) == 64 && WindowPointer::SizeFor(1.25f) == 40 && WindowPointer::SizeFor(0) == 32 && WindowPointer::SizeFor(100) == 128 && WindowPointer::SizeFor(0.1f) == 16);
	for (const float scale: {0.77f, 1.1f, 1.33f, 1.7f, 2.45f}) {
		CHECK(WindowPointer::SizeFor(scale) % 2 == 0);
	}
	// White in the middle, then dark, then nothing; the same to all sides of the hot spot; and smaller while it is pressed.
	for (const int size: {16, 32, 64, 128}) {
		std::array<float, 2> across = {}; // in parts of the picture
		for (const bool pressed: {false, true}) {
			SDL_Surface* const picture = WindowPointer::Picture(size, pressed);
			CHECK(picture != nullptr && picture->w == size && picture->h == size && picture->format == SDL_PIXELFORMAT_ARGB8888);
			if (picture == nullptr) {
				return;
			}
			const SDL_PropertiesID about = SDL_GetSurfaceProperties(picture);
			CHECK(SDL_GetNumberProperty(about, SDL_PROP_SURFACE_HOTSPOT_X_NUMBER, 0) == size / 2 && SDL_GetNumberProperty(about, SDL_PROP_SURFACE_HOTSPOT_Y_NUMBER, 0) == size / 2);
			const auto at = [&](int x, int y) { return reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(picture->pixels) + static_cast<ptrdiff_t>(y) * picture->pitch)[x]; };
			CHECK(at(size / 2, size / 2) == 0xffffffff && at(0, 0) == 0 && at(size / 2, 0) == 0 && at(0, size / 2) == 0);
			bool same = true, dark = false;
			for (int y = 0; y < size; y++) {
				for (int x = 0; x < size; x++) {
					same = same && at(x, y) == at(size - 1 - x, y) && at(x, y) == at(y, x);
				}
			}
			for (int x = 0; x < size / 2; x++) {
				const uint32_t p = at(x, size / 2);
				across[pressed ? 1 : 0] += static_cast<float>(p >> 24u) / 255 * 2 / static_cast<float>(size);
				dark = dark || ((p >> 24u) > 200 && (p & 0xffu) < 80);
			}
			CHECK(same && dark);
			SDL_DestroySurface(picture);
		}
		CHECK(std::abs(across[0] - 0.64f) < 0.02f && std::abs(across[1] / across[0] - 0.7f) < 0.02f);
	}
}

// And in the app: it is SDL's own that is there, so that whoever shows the window moves it.
void PointerInTheApp() {
	const auto button = [](Uint32 type, Uint8 which) {
		SDL_Event e     = {};
		e.type          = type;
		e.button.button = which;
		e.button.down   = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
		e.button.x = e.button.y = 1;
		SDL_PushEvent(&e);
	};
	for (const char* const wish: {"arrow", "dot"}) {
		SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_POINTER", wish, true);
		const OwnFolder folder({});
		AppWindow       window;
		Error           error;
		Options         o = Hidden("", "");
		o.keys            = folder.path;
		CHECK(window.Begin(o, error) && window.Step(error));
		SDL_Cursor* const arrow = SDL_GetDefaultCursor();
		SDL_Cursor* const rests = SDL_GetCursor();
		CHECK(SDL_CursorVisible() && (rests != arrow) == (std::strcmp(wish, "dot") == 0));
		button(SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_BUTTON_RIGHT);
		CHECK(window.Step(error) && SDL_GetCursor() == rests);
		button(SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_BUTTON_LEFT);
		CHECK(window.Step(error));
		SDL_Cursor* const pressed = SDL_GetCursor();
		CHECK((pressed != rests) == (rests != arrow) && (pressed != arrow) == (rests != arrow) && window.Step(error) && SDL_GetCursor() == pressed);
		button(SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_LEFT);
		CHECK(window.Step(error) && SDL_GetCursor() == rests);
		button(SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_BUTTON_LEFT);
		SDL_Event lost = {};
		lost.type      = SDL_EVENT_WINDOW_FOCUS_LOST;
		SDL_PushEvent(&lost);
		CHECK(window.Step(error) && SDL_GetCursor() == rests); // held, and it is another window's
		window.End();
	}
	SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_POINTER");
}

// A page on which nothing moves is not drawn again and again, and whatever changes it is seen at once all the same.
void StillPage() {
	for (const bool always: {true, false}) { // as it was before, to compare
		always ? SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_DRAW", "always", true) : SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_DRAW");
		const OwnFolder folder({});
		AppWindow       window;
		Error           error;
		Options         o = Hidden("", "");
		o.keys            = folder.path;
		if (!window.Begin(o, error)) {
			CHECK(always); // (no graphics card: as in the other tests)
			return;
		}
		window.StillAfter(100000);
		uint32_t   rounds = 0;
		const auto frames = [&] { return window.TheScreen().Figures().frames; };
		const auto until  = [&](const std::function<bool()>& is, uint64_t most_us) { // and how long that took; 0: it was not so
			const uint64_t began = NowUs();
			while (NowUs() - began < most_us) {
				CHECK(window.Step(error));
				rounds++;
				if (is()) {
					return std::max<uint64_t>(NowUs() - began, 1);
				}
			}
			return uint64_t {0};
		};
		const auto goes_on = [&](uint64_t us) { until([] { return false; }, us); };
		const auto rests   = [&] { // until it does
			goes_on(always ? 50000 : 120000);
			for (int i = 0; i < 100 && !always; i++) {
				const uint32_t before = std::exchange(rounds, 0);
				goes_on(100000);
				if (rounds <= 3) {
					rounds = before;
					return;
				}
			}
		};
		rests();
		rounds                 = 0;
		const uint64_t before  = frames();
		const uint64_t cpu     = SDL_GetTicksNS();
		const auto     clock   = std::clock();
		goes_on(600000);
		std::printf("a still page%s: %u rounds and %u pictures in 0.6 s, %.1f ms of the processor in a second\n", always ? ", always drawn" : "", rounds, static_cast<uint32_t>(frames() - before),
		            static_cast<double>(std::clock() - clock) * 1000 / CLOCKS_PER_SEC * 1e9 / static_cast<double>(SDL_GetTicksNS() - cpu));
		if (always) {
			CHECK(rounds > 18 && frames() - before >= rounds - 1);
			continue;
		}
		CHECK(rounds >= 6 && rounds <= 15 && frames() - before >= 1 && frames() - before <= 2); // (each half second, should the system have lost it)

		// A press early in a round, from another thread as the system brings it. Who sat the round out would need more than 40 ms, each time. (The machine may be busy with others: the best counts.)
		std::array<uint64_t, 4> took = {};
		for (size_t i = 0; i < took.size(); i++) {
			rests();
			const uint64_t        drawn = frames();
			std::atomic<uint64_t> at    = 0;
			std::thread           presses([&] {
				SDL_Delay(static_cast<Uint32>(1 + i * 2));
				at = NowUs();
				PushKey(i % 2 == 0 ? SDL_SCANCODE_UP : SDL_SCANCODE_DOWN);
			});
			const auto focus = window.ThePages().Focus();
			CHECK(until([&] { return window.ThePages().Focus() != focus; }, SECOND_US) != 0 && frames() > drawn);
			took[i] = NowUs() - at;
			presses.join();
		}
		std::ranges::sort(took);
		std::printf("a press is on the page after %.1f to %.1f ms\n", static_cast<double>(took.front()) / 1000, static_cast<double>(took.back()) / 1000);
		CHECK(took.front() < 30000);

		// The window was covered, and the system wants it once more, though it is the same.
		rests();
		uint64_t  drawn = frames();
		SDL_Event e     = {};
		e.type          = SDL_EVENT_WINDOW_EXPOSED;
		SDL_PushEvent(&e);
		CHECK(window.Step(error) && frames() == drawn + 1);

		// A pad that lies on the table says much and means nothing. One that is pressed does, and held it goes on at each refresh, also where there is nothing more to go to.
		const VirtualPad pad;
		rests();
		const uint64_t began = NowUs();
		for (int i = 0; i < 10; i++) {
			SDL_Event a   = {};
			a.type        = SDL_EVENT_GAMEPAD_AXIS_MOTION;
			a.gaxis.which = 77;
			a.gaxis.value = static_cast<Sint16>(300 + i);
			SDL_PushEvent(&a);
			CHECK(window.Step(error));
		}
		CHECK(NowUs() - began > 400000); // (ten rounds of it)
		const auto focus = window.ThePages().Focus();
		pad.Set(SDL_GAMEPAD_BUTTON_DPAD_UP, true);
		CHECK(window.Step(error) && window.ThePages().Focus() != focus);
		goes_on(200000);
		rounds = 0;
		goes_on(200000);
		CHECK(rounds > 6);
		pad.Set(SDL_GAMEPAD_BUTTON_DPAD_UP, false);

		// Something comes that nobody has pressed.
		rests();
		drawn = frames();
		window.Data().HasCrashed("~/somewhere");
		const uint64_t came = until([&] { return frames() > drawn && window.ThePages().Asked() == Question::Problem; }, SECOND_US);
		CHECK(came != 0 && came < 150000);
		goes_on(300000); // (a press right after a question came does not count)
		rests();
		CHECK(window.ThePages().Asked() == Question::Problem);
		PushKey(SDL_SCANCODE_ESCAPE);
		CHECK(window.Step(error) && window.Data().State().problem == Problem::None);
		window.End();
	}
}

// What is said of full colour at the start counts for that start alone.
void SaidOfFullColour() {
	for (const bool set: {false, true}) {
		const OwnFolder folder({.full_colour = set});
		Error           error;
		Options         o = Hidden("", "");
		o.keys            = folder.path;
		for (const auto said: {std::optional<bool>(!set), std::optional<bool>(set), std::optional<bool>()}) {
			AppWindow window;
			o.full_colour = said;
			CHECK(window.Begin(o, error) && window.Data().State().settings.full_colour == set && window.Step(error));
			window.End();
			Settings     kept;
			SettingsFile file;
			file.Open(folder.path / "settings", kept);
			CHECK(kept.full_colour == set);
		}
	}
}

// Steam was to start it, and has not (app/system/throughSteam.h): the report says why, and the page says it where the player has to know.
void OutsideSteam() {
	for (const bool matters: {false, true}) {
		const OwnFolder folder({});
		Error           error;
		Options         o = Hidden("", "");
		o.keys            = folder.path;
		o.report          = folder.path;
		o.not_by_steam    = "a reason";
		o.no_controllers  = matters;
		AppWindow window;
		CHECK(window.Begin(o, error) && window.Step(error) && window.Data().State().problem == (matters ? Problem::OutsideSteam : Problem::None));
		window.End();
		std::ifstream     file(folder.path / "report.txt");
		const std::string report {std::istreambuf_iterator<char>(file), {}};
		CHECK(report.find("not started through Steam: a reason") != std::string::npos);
	}
}

// What the system says of the desktop, for as long as this is there.
class DesktopIs {
public:
	explicit DesktopIs(const char* name) {
		for (size_t i = 0; i < NAMES.size(); i++) {
			const char* const was = SDL_getenv(NAMES[i]);
			m_was[i]              = was != nullptr ? std::optional<std::string>(was) : std::nullopt;
			Set(NAMES[i], i == 0 ? std::optional<std::string>(name) : std::nullopt);
		}
	}
	~DesktopIs() {
		for (size_t i = 0; i < NAMES.size(); i++) {
			Set(NAMES[i], m_was[i]);
		}
	}
	DesktopIs(const DesktopIs&)            = delete;
	DesktopIs& operator=(const DesktopIs&) = delete;

private:
	static constexpr std::array NAMES = {"XDG_CURRENT_DESKTOP", "KDE_FULL_SESSION", "GAMESCOPE_WAYLAND_DISPLAY"};

	static void Set(const char* name, const std::optional<std::string>& value) {
		value ? SDL_SetEnvironmentVariable(SDL_GetEnvironment(), name, value->c_str(), true) : SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), name);
		value ? SDL_setenv_unsafe(name, value->c_str(), 1) : SDL_unsetenv_unsafe(name); // (SDL reads the program's anew after SDL_Quit)
	}

	std::array<std::optional<std::string>, 3> m_was;
};

// Where gamescope shows the window by itself it opens in full screen, until the player says otherwise: on the page, or at the start.
void InGamingMode() {
	if (ThisSystem::Edition() == "steamos vr") {
		return; // a headset
	}
	for (const char* const desktop: {"gamescope", "KDE", ""}) {
		const DesktopIs here(desktop);
		for (const char* const kept: {"", "full-screen 0\n", "full-screen 0\nfull-screen-chosen 1\n", "full-screen 1\n"}) {
			for (const auto said: {std::optional<bool>(), std::optional<bool>(false), std::optional<bool>(true)}) {
				const OwnFolder folder({});
				const std::string text = kept;
				Error             error;
				CHECK(WriteOwnFile(folder.path / "settings", {reinterpret_cast<const uint8_t*>(text.data()), text.size()}, true, error));
				AppWindow         window;
				Options           o = Hidden("", "");
				o.keys              = folder.path;
				o.fullscreen        = said;
				CHECK(window.Begin(o, error));
				if (window.TheWindow() == nullptr) {
					return;
				}
				const auto full   = [&] { return (SDL_GetWindowFlags(window.TheWindow()) & SDL_WINDOW_FULLSCREEN) != 0; };
				const bool chosen = std::strstr(kept, " 1") != nullptr;
				const bool opens  = said.value_or(chosen ? std::strstr(kept, "full-screen 1") != nullptr : std::strcmp(desktop, "gamescope") == 0);
				CHECK(window.Step(error) && window.Step(error) && full() == opens && window.Data().State().fullscreen == opens); // which the row says
				if (said || !opens) {
					continue;
				}
				// One press on the row, and it is a window, also from the next start on.
				auto settings       = window.Data().State().settings;
				settings.fullscreen = false;
				settings.fullscreen_presses++;
				settings.fullscreen_chosen = true; // (as the page does it: ui-tests)
				window.Data().Set(settings);
				CHECK(window.Step(error) && window.Step(error) && !full());
				window.End();
				CHECK(window.Begin(o, error) && !full());
			}
		}
	}
}

// How the window opens, and what changes it then. A hidden one is not seen in either way, but SDL knows how it would be.
void FullScreen() {
	const DesktopIs desktop("");
	for (const bool set: {false, true}) {
		for (const auto said: {std::optional<bool>(), std::optional<bool>(false), std::optional<bool>(true)}) {
			const OwnFolder folder({.fullscreen = set});
			AppWindow       window;
			Error           error;
			Options         o = Hidden("", "");
			o.keys            = folder.path;
			o.fullscreen      = said;
			const auto full   = [&] { return (SDL_GetWindowFlags(window.TheWindow()) & SDL_WINDOW_FULLSCREEN) != 0; };
			const auto steps  = [&] { return window.Step(error) && window.Step(error); };
			const auto change = [&](bool to) {
				auto settings       = window.Data().State().settings;
				settings.fullscreen = to;
				window.Data().Set(settings);
				return steps();
			};
			CHECK(window.Begin(o, error) && window.Data().State().settings.fullscreen == set);
			if (window.TheWindow() == nullptr) {
				std::printf("no window here: how it opens is not tested\n");
				return;
			}
			CHECK(full() == said.value_or(set) && steps() && full() == said.value_or(set)); // and it stays so
			PushKey(SDL_SCANCODE_F11);
			CHECK(steps() && full() != said.value_or(set) && window.Data().State().settings.fullscreen == set);
			CHECK(steps() && full() != said.value_or(set));
			// The row says how the window is, and each press makes it the other: also when that is what was set all along.
			const auto press = [&] {
				auto settings       = window.Data().State().settings;
				settings.fullscreen = !*window.Data().State().fullscreen;
				settings.fullscreen_presses++;
				window.Data().Set(settings);
				return steps();
			};
			for (int i = 0; i < 3; i++) {
				const bool was = full();
				CHECK(window.Data().State().fullscreen == was && press() && full() != was && window.Data().State().fullscreen == !was && window.Data().State().settings.fullscreen == !was);
			}
			for (const bool to: {!set, set, !set}) {
				CHECK(change(to) && full() == to);
			}
			window.End();
			// What was said or pressed is not kept, and what was set is.
			o.fullscreen.reset();
			CHECK(window.Begin(o, error) && window.Data().State().settings.fullscreen == !set && full() == !set);
			PushKey(SDL_SCANCODE_F11);
			CHECK(steps() && full() == set);
			window.End();
			CHECK(window.Begin(o, error) && full() == !set);
		}
	}
}

// The player's wish on the settings page gets to the library, here a folder in place of Steam's own; hidden and without one there is no library.
void InSteam() {
	const auto folder = std::filesystem::temp_directory_path() / ("kytylink window steam " + std::to_string(NowUs()));
	const auto config = folder / "userdata" / "10" / "config";
	std::filesystem::create_directories(config);
	std::ofstream(config / "localconfig.vdf") << "x";
	for (const bool there: {false, true}) {
		AppWindow window;
		Error     error;
		Options   o = Hidden("192.0.2.7", SECRET_FILE);
		o.steam     = there ? folder : std::filesystem::path();
		CHECK(window.Begin(o, error) && window.Step(error));
		CHECK(window.Data().State().steam == (there ? SteamEntry::Missing : SteamEntry::NotHere) && !std::filesystem::exists(config / "shortcuts.vdf"));
		window.Data().AddToSteam();
		CHECK(window.Step(error) && window.Data().State().steam == (there ? SteamEntry::There : SteamEntry::NotHere) && std::filesystem::exists(config / "shortcuts.vdf") == there);
	}
	std::error_code ignored;
	std::filesystem::remove_all(folder, ignored);
}

// A newer version: the setting decides whether it is looked for at all, and a press on "Update" ends the app with the new one's program to start. A hidden app looks for none by itself.
void ANewerVersion() {
	const auto folder = std::filesystem::temp_directory_path() / ("kytylink window update " + std::to_string(NowUs()));
	std::filesystem::create_directories(folder);
	MadeUp::Signer            signer;
	MadeUp::Page              page;
	MadeUp::NotedPlace::Notes notes;
	page.Put(signer, "99.0.0", "a package");
	AppWindow window;
	Error     error;
	CHECK(window.Begin(Hidden("192.0.2.7", SECRET_FILE), error) && window.Step(error) && window.Data().State().update.step == UpdateStep::NotHere);
	const auto steps = [&](const auto& until) {
		for (const uint64_t end = NowUs() + 4 * SECOND_US; NowUs() < end;) {
			if (!window.Step(error) || until()) {
				break;
			}
		}
		return until();
	};
	auto settings              = window.Data().State().settings;
	settings.looks_for_updates = false;
	window.Data().Set(settings);
	window.PretendUpdates(std::make_unique<Updater>(UpdaterSettings {.keys = {signer.Shown()}, .releases = "r", .own = *ReadVersion("0.1.2"), .folder = folder, .first_us = 1000, .again_us = 1000}, std::make_unique<MadeUp::PageFetcher>(page), std::make_unique<MadeUp::NotedPlace>(notes)));
	CHECK(steps([&] { return window.Data().State().update.step == UpdateStep::None; }));
	for (int i = 0; i < 10; i++) {
		CHECK(window.Step(error));
	}
	CHECK(page.Asked() == 0);
	settings.looks_for_updates = true;
	window.Data().Set(settings);
	CHECK(steps([&] { return window.Data().State().update.step == UpdateStep::Offered; }) && window.Data().State().update.version == "99.0.0");
	// (It may be on its way to a system: then not now. TheData and TheLibrary have when that is.)
	window.Data().Disconnect();
	CHECK(steps([&] { return window.Data().State().update.may; }) && window.Next().empty() && notes.begun == 0);
	window.Data().Update();
	bool runs = true;
	for (const uint64_t end = NowUs() + 4 * SECOND_US; runs && NowUs() < end;) {
		runs = window.Step(error);
	}
	CHECK(!runs && !error.Any() && window.Next() == "the new one" && notes.swapped == 1 && notes.package == "a package");
	window.End();
	std::error_code ignored;
	std::filesystem::remove_all(folder, ignored);
}

bool HasWindow() {
	int          n   = 0;
	SDL_Window** all = SDL_GetWindows(&n);
	SDL_free(all);
	return n != 0;
}

// Fingers on the title's picture and on the panel over it while Steam's menu opens and closes. The panel is open when it returns.
void FingersUnderTheMenu(Stage& s, const std::function<void(bool)>& menu) {
	// A finger on the picture is one on the pad's touchpad. The menu lifts it, and it counts from its next touch on; so does one that came down under the menu.
	const auto finger = [](Uint32 type, SDL_FingerID id, float x, float y) {
		SDL_Event e        = {};
		e.type             = type;
		e.tfinger.touchID  = 5;
		e.tfinger.fingerID = id;
		e.tfinger.x        = x;
		e.tfinger.y        = y;
		SDL_PushEvent(&e);
	};
	const auto&   touches = s.pad.state.touches;
	const uint8_t clicks  = s.Presses(PadButton::Touchpad);
	finger(SDL_EVENT_FINGER_DOWN, 3, 0.4f, 0.5f);
	CHECK(s.Until([&] { return touches[0].down; }, SECOND_US));
	const auto counts  = [&] { return touches[0].count + touches[1].count; };
	const int  begun   = counts();
	const auto nothing = [&] { return !touches[0].down && !touches[1].down && counts() == begun && !s.pad.state.IsHeld(PadButton::Touchpad) && s.Presses(PadButton::Touchpad) == clicks; };
	menu(true);
	CHECK(s.Until(nothing, SECOND_US));
	finger(SDL_EVENT_FINGER_MOTION, 3, 0.5f, 0.5f);
	finger(SDL_EVENT_FINGER_DOWN, 4, 0.6f, 0.5f);
	finger(SDL_EVENT_FINGER_UP, 4, 0.6f, 0.5f);
	finger(SDL_EVENT_FINGER_DOWN, 5, 0.6f, 0.5f);
	s.For(700000); // longer than a finger has to stay to hold the touchpad pressed
	CHECK(nothing() && s.window.ThePages().Alone());
	menu(false);
	CHECK(s.Until([&] { return s.window.TitleHasPads(); }, SECOND_US));
	finger(SDL_EVENT_FINGER_MOTION, 3, 0.4f, 0.6f);
	finger(SDL_EVENT_FINGER_MOTION, 5, 0.6f, 0.6f);
	s.For(700000);
	CHECK(nothing()); // both are still down
	finger(SDL_EVENT_FINGER_UP, 3, 0.4f, 0.6f);
	finger(SDL_EVENT_FINGER_UP, 5, 0.6f, 0.6f);
	s.For(200000);
	CHECK(nothing() && s.window.ThePages().Alone());
	finger(SDL_EVENT_FINGER_DOWN, 3, 0.4f, 0.5f);
	CHECK(s.Until([&] { return touches[0].down; }, SECOND_US));
	finger(SDL_EVENT_FINGER_UP, 3, 0.4f, 0.5f);
	CHECK(s.Until([&] { return s.Presses(PadButton::Touchpad) == static_cast<uint8_t>(clicks + 1) && !s.pad.state.IsHeld(PadButton::Touchpad) && !touches[0].down; }, SECOND_US));
	// The pages take nothing either.
	s.window.Data().OpenPanel();
	CHECK(s.Until([&] { return s.IsAt(Page::Panel); }, SECOND_US));
	s.For(400000);
	const auto on_continue = [&](Uint32 type, SDL_FingerID id) {
		int          width = 0, height = 0, n = 0;
		SDL_Window** all   = SDL_GetWindows(&n);
		const auto&  parts = s.window.ThePages().Elements();
		const auto   to    = std::ranges::find(parts, Act::Continue, &Element::act);
		CHECK(n == 1 && SDL_GetWindowSize(all[0], &width, &height) && to != parts.end());
		SDL_free(all);
		if (to != parts.end() && width > 0 && height > 0) {
			const Rect  r     = s.window.ThePages().Shown(*to);
			const float scale = s.window.ThePages().Scale();
			finger(type, id, r.CentreX() * scale / static_cast<float>(width), r.CentreY() * scale / static_cast<float>(height));
		}
	};
	on_continue(SDL_EVENT_FINGER_DOWN, 6); // as the menu opens
	s.For(50000);
	menu(true);
	s.For(100000);
	on_continue(SDL_EVENT_FINGER_DOWN, 7); // a tap under it
	on_continue(SDL_EVENT_FINGER_UP, 7);
	on_continue(SDL_EVENT_FINGER_DOWN, 8);
	s.For(400000);
	CHECK(s.IsAt(Page::Panel));
	menu(false);
	s.For(500000);
	on_continue(SDL_EVENT_FINGER_UP, 8);
	on_continue(SDL_EVENT_FINGER_UP, 6);
	s.For(300000);
	CHECK(s.IsAt(Page::Panel));
	on_continue(SDL_EVENT_FINGER_DOWN, 6);
	on_continue(SDL_EVENT_FINGER_UP, 6);
	CHECK(s.Until([&] { return s.window.ThePages().Alone(); }, SECOND_US));
	// Nor does a page take a finger that was the title's as it came.
	s.For(400000);
	finger(SDL_EVENT_FINGER_DOWN, 6, 0.4f, 0.5f);
	CHECK(s.Until([&] { return touches[0].down; }, SECOND_US));
	s.window.Data().OpenPanel();
	CHECK(s.Until([&] { return s.IsAt(Page::Panel); }, SECOND_US));
	s.For(500000);
	on_continue(SDL_EVENT_FINGER_UP, 6);
	s.For(300000);
	CHECK(s.IsAt(Page::Panel));
}

// Returns false when there is nothing to test it with.
bool Whole(const SessionSecret& secret) {
	Stage s(secret);
	s.sends = false;
	if (!s.Begin()) {
		return false;
	}
	{
		const auto light = ThisSystem::LightOf(SDL_GetPointerProperty(SDL_GetDisplayProperties(SDL_GetPrimaryDisplay()), SDL_PROP_DISPLAY_WINDOWS_HMONITOR_POINTER, nullptr));
		std::printf("this screen: %.0f, %.0f and %.4f nits\n", light ? static_cast<double>(light->Peak()) : 0, light ? static_cast<double>(light->Frame()) : 0, light ? static_cast<double>(light->Least()) : 0);
		CHECK((!light || IsRight(*light)) && !ThisSystem::LightOf(nullptr));
	}
	{
		const VirtualPad pad;
		const auto       tap = [&](SDL_GamepadButton b) {
			pad.Set(b, true);
			s.For(40000);
			pad.Set(b, false);
			s.For(40000);
		};
		CHECK(s.Until([&] { return s.window.Status().link == LinkStep::Connected; }));
		s.For(300000);
		CHECK(s.IsAt(Page::Library) && !s.window.TitleHasPads() && SDL_CursorVisible()); // it loads
		const auto clicks_through = [] { return SDL_GetHintBoolean(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, false); };
		CHECK(clicks_through()); // the pages take the click that brings the window to the front, and the title does not
		s.sends = true;
		CHECK(s.Until([&] { return s.window.TitleHasPads() && s.pad.plugged != 0; }));
		CHECK(s.window.ThePages().Alone() && !clicks_through() && !SDL_CursorVisible());

		// To the host and back.
		CHECK(std::strcmp(s.pad.about.name.data(), "Made-up pad") == 0);
		pad.Set(SDL_GAMEPAD_BUTTON_SOUTH, true);
		CHECK(s.Until([&] { return pad.motor == 30000; }, SECOND_US) && s.Presses(PadButton::South) == 1);
		pad.Set(SDL_GAMEPAD_BUTTON_SOUTH, false);
		CHECK(s.Until([&] { return pad.motor == 0; }, SECOND_US));

		// The panel by the chord, and out of it by the button that means something to the title too.
		pad.Set(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
		pad.Set(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
		s.For(40000);
		tap(SDL_GAMEPAD_BUTTON_BACK);
		pad.Set(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false);
		pad.Set(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, false);
		CHECK(s.Until([&] { return s.IsAt(Page::Panel); }, SECOND_US) && !s.window.TitleHasPads() && s.Presses(PadButton::Back) == 0 && SDL_CursorVisible());
		s.For(400000); // the pages take no press before it could be seen what it is for
		const uint64_t shown = s.window.Pictures().taken;
		pad.Set(SDL_GAMEPAD_BUTTON_SOUTH, true);
		CHECK(s.Until([&] { return s.window.ThePages().Alone(); }, SECOND_US));
		s.For(300000); // held for so long
		pad.Set(SDL_GAMEPAD_BUTTON_SOUTH, false);
		s.For(100000);
		CHECK(s.window.TitleHasPads() && s.Presses(PadButton::South) == 1 && s.Until([&] { return s.window.Pictures().taken > shown + 10; })); // (as fast as it draws)
		tap(SDL_GAMEPAD_BUTTON_SOUTH);
		CHECK(s.Presses(PadButton::South) == 2);

		// Escape opens it and closes it, once each.
		for (int i = 0; i < 10; i++) {
			PushKey(SDL_SCANCODE_ESCAPE);
			SDL_Delay(i % 2 == 0 ? 5 : 0); // whichever of the two threads is the first to see it
			CHECK(s.Until([&] { return s.IsAt(Page::Panel); }, SECOND_US));
			s.For(100000);
			CHECK(s.IsAt(Page::Panel));
			PushKey(SDL_SCANCODE_ESCAPE);
			CHECK(s.Until([&] { return s.window.ThePages().Alone(); }, SECOND_US));
			s.For(100000);
			CHECK(s.window.ThePages().Alone() && s.window.TitleHasPads());
		}

		// The connection breaks and comes back: the title stays on the screen, and the pad is there again with its presses counted anew.
		const uint32_t before = s.window.Status().connection;
		s.host.SendAway({.reason = CloseReason::Broken});
		bool stayed = true;
		CHECK(s.Until([&] {
			stayed = stayed && s.window.ThePages().Alone();
			return s.window.Status().connection > before && s.pad.plugged != 0;
		}));
		CHECK(stayed);
		tap(SDL_GAMEPAD_BUTTON_SOUTH);
		CHECK(s.Presses(PadButton::South) == 1);

		// The title ends while the button is held.
		pad.Set(SDL_GAMEPAD_BUTTON_SOUTH, true);
		CHECK(s.Until([&] { return pad.motor == 30000; }, SECOND_US));
		s.host.SendAway({.reason = CloseReason::TitleEnded});
		CHECK(s.Until([&] { return s.window.ThePages().Asked() == Question::Problem; }, 2 * SECOND_US));
		CHECK(s.Until([&] { return pad.motor == 0; }, 2 * SECOND_US) && !s.window.TitleHasPads());
		pad.Set(SDL_GAMEPAD_BUTTON_SOUTH, false);
		s.For(2 * SECOND_US);
		tap(SDL_GAMEPAD_BUTTON_SOUTH); // "Back"
		CHECK(s.window.Data().State().problem == Problem::None && s.IsAt(Page::Systems));
		// The system is there to be picked again, and has the focus.
		s.For(400000);
		tap(SDL_GAMEPAD_BUTTON_SOUTH);
		CHECK(s.Until([&] { return s.window.TitleHasPads(); }));
	}
	// Mute in background. The pieces go on coming and are played on, so that nothing old is heard afterwards, and the host is told nothing.
	{
		const auto loud  = [&] { return s.window.Sound().loud; };
		const auto mutes = [&](bool on) {
			auto settings        = s.window.Data().State().settings;
			settings.mute_behind = on;
			s.window.Data().Set(settings);
		};
		const auto before = s.window.Sound();
		const auto status = s.host.Status();
		CHECK(before.loud == 1);
		s.window.PretendFront(false);
		s.For(200000);
		CHECK(loud() == 1); // it is off as long as nobody wants it
		mutes(true);
		CHECK(s.Until([&] { return loud() == 0; }, SECOND_US / 5));
		s.For(SECOND_US);
		CHECK(loud() == 0 && s.window.Sound().pieces > before.pieces + 300 && s.window.Status().link == LinkStep::Connected);
		for (const bool front: {true, false, true}) { // Alt and Tab
			s.window.PretendFront(front);
			CHECK(s.Until([&] { return loud() == (front ? 1 : 0); }, SECOND_US / 5));
		}
		s.window.PretendFront(false);
		CHECK(s.Until([&] { return loud() == 0; }, SECOND_US / 5));
		mutes(false);
		CHECK(s.Until([&] { return loud() == 1; }, SECOND_US / 5));
		s.window.PretendFront(true);
		CHECK(s.Until([&] { return s.window.TitleHasPads(); }, SECOND_US)); // the second picture after it, at the soonest
		const auto after = s.window.Sound();
		CHECK(after.waiting_ms < 150 && s.host.Status().connection == status.connection && s.host.Status().app == status.app && s.window.TitleHasPads());
	}
	// Pads in background: only as the player wants it, and never the keyboard. The panel over the title can be left by the pad that has opened it, and the other pages take nothing.
	{
		const auto counts = [&](bool on) {
			auto settings        = s.window.Data().State().settings;
			settings.pads_behind = on;
			s.window.Data().Set(settings);
		};
		const auto has = [&](bool pads, bool keys) { return s.window.TitleHasPads() == pads && s.window.TitleHasKeys() == keys; };
		CHECK(has(true, true));
		s.window.PretendFront(false);
		s.For(300000);
		CHECK(has(false, false));
		counts(true);
		CHECK(s.Until([&] { return has(true, false); }, SECOND_US));
		s.window.Data().OpenPanel();
		CHECK(s.Until([&] { return s.IsAt(Page::Panel); }, SECOND_US) && has(false, false));
		s.window.Data().Continue();
		CHECK(s.Until([&] { return has(true, false); }, SECOND_US));
		s.window.PretendFront(true);
		CHECK(s.Until([&] { return has(true, true); }, SECOND_US));
		s.window.PretendFront(false);
		CHECK(s.Until([&] { return has(true, false); }, SECOND_US));
		counts(false);
		CHECK(s.Until([&] { return has(false, false); }, SECOND_US));
		s.window.PretendFront(true);
		CHECK(s.Until([&] { return has(true, true); }, SECOND_US));
	}
	// Steam's menu over the window: all is let go, nothing more comes, also with "Pads in background"; picture and sound go on, and what is still held afterwards does not count.
	{
		MadeUpGamescope    gamescope {{.input_app = 5, .shown_app = 5}};
		const VirtualPad   pad;
		const auto         menu     = [&](bool open) { gamescope.says.input_app = open ? 769 : 5; };
		const auto         behind   = s.window.Data().State().settings;
		auto               settings = behind;
		settings.pads_behind = settings.mute_behind = true;
		s.window.Data().Set(settings);
		s.window.PretendGamescope(gamescope.Root());
		CHECK(s.Until([&] { return s.pad.plugged != 0 && s.window.TitleHasPads(); }, 2 * SECOND_US));
		s.For(100000);
		pad.Set(SDL_GAMEPAD_BUTTON_SOUTH, true);
		CHECK(s.Until([&] { return s.pad.state.IsHeld(PadButton::South); }, SECOND_US));
		const uint8_t  presses = s.Presses(PadButton::South);
		const uint64_t taken   = s.window.Pictures().taken;
		menu(true);
		CHECK(s.Until([&] { return !s.pad.state.IsHeld(PadButton::South); }, SECOND_US) && !s.window.TitleHasPads() && !s.window.TitleHasKeys());
		CHECK(s.Until([&] { return s.host.Status().covered; }, SECOND_US)); // the title can be told
		pad.Set(SDL_GAMEPAD_BUTTON_EAST, true);
		PushKey(SDL_SCANCODE_F11);
		PushKey(SDL_SCANCODE_ESCAPE);
		s.For(400000);
		CHECK(s.pad.state.held == 0 && s.Presses(PadButton::South) == presses && s.window.ThePages().Alone());
		CHECK(s.window.Pictures().taken > taken && s.window.Sound().loud == 1 && s.window.Status().link == LinkStep::Connected);
		menu(false);
		CHECK(s.Until([&] { return s.window.TitleHasPads(); }, SECOND_US));
		CHECK(s.Until([&] { return !s.host.Status().covered; }, SECOND_US));
		s.For(200000);
		CHECK(s.pad.state.held == 0); // they are still down
		// Two menus right after each other, as they are opened: nothing in between is a press.
		for (int i = 0; i < 4; i++) {
			menu(i % 2 == 0);
			s.For(i % 2 == 0 ? 200000 : 500000);
			CHECK(s.pad.state.held == 0 && s.Presses(PadButton::South) == presses && s.window.TitleHasPads() == (i % 2 != 0));
		}
		pad.Set(SDL_GAMEPAD_BUTTON_SOUTH, false);
		pad.Set(SDL_GAMEPAD_BUTTON_EAST, false);
		s.For(50000);
		pad.Set(SDL_GAMEPAD_BUTTON_SOUTH, true);
		CHECK(s.Until([&] { return s.pad.state.IsHeld(PadButton::South) && s.Presses(PadButton::South) == static_cast<uint8_t>(presses + 1); }, SECOND_US));
		pad.Set(SDL_GAMEPAD_BUTTON_SOUTH, false);
		if (HasWindow()) {
			FingersUnderTheMenu(s, menu);
		} else { // where nothing has a screen: "opens" has it there
			s.window.Data().OpenPanel();
			CHECK(s.Until([&] { return s.IsAt(Page::Panel); }, SECOND_US));
			s.For(400000);
		}
		const uint64_t focus = s.window.ThePages().Focus();
		menu(true);
		for (const SDL_GamepadButton b: {SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH}) {
			pad.Set(b, true);
			s.For(40000);
			pad.Set(b, false);
			s.For(40000);
		}
		CHECK(s.IsAt(Page::Panel) && s.window.ThePages().Focus() == static_cast<int>(focus));
		PushKey(SDL_SCANCODE_DOWN); // Steam's own keyboard types into the page below it
		CHECK(s.Until([&] { return s.window.ThePages().Focus() != static_cast<int>(focus); }, SECOND_US) && s.IsAt(Page::Panel));
		pad.Set(SDL_GAMEPAD_BUTTON_EAST, true); // which closes the menu,
		menu(false);
		s.For(30000);
		pad.Set(SDL_GAMEPAD_BUTTON_EAST, false);
		s.For(200000);
		CHECK(s.IsAt(Page::Panel)); // and not the panel
		pad.Set(SDL_GAMEPAD_BUTTON_EAST, true);
		CHECK(s.Until([&] { return s.window.ThePages().Alone(); }, SECOND_US));
		pad.Set(SDL_GAMEPAD_BUTTON_EAST, false);
		s.window.PretendGamescope(nullptr);
		s.window.Data().Set(behind);
	}
	// No pad is there any more: the keyboard is one from its first key on.
	s.For(300000);
	CHECK(s.pad.plugged == 0);
	SDL_Event key    = {};
	key.type         = SDL_EVENT_KEY_DOWN;
	key.key.scancode = SDL_SCANCODE_SPACE;
	key.key.down     = true;
	SDL_PushEvent(&key);
	CHECK(s.Until([&] { return s.pad.state.IsHeld(PadButton::South); }, SECOND_US) && std::strcmp(s.pad.about.name.data(), "Keyboard and mouse") == 0);
	key.type     = SDL_EVENT_KEY_UP;
	key.key.down = false;
	SDL_PushEvent(&key);
	CHECK(s.Until([&] { return !s.pad.state.IsHeld(PadButton::South); }, SECOND_US));

	const auto pictures = s.window.Pictures();
	std::printf("%u pictures sent, %llu taken, %llu with holes; %llu pieces of sound\n", s.sent, static_cast<unsigned long long>(pictures.taken),
	            static_cast<unsigned long long>(pictures.holes), static_cast<unsigned long long>(s.window.Sound().pieces));
	CHECK(s.window.TheScreen().Figures().refused == 0);
	CHECK(pictures.taken > s.sent * 3 / 4 && s.window.Sound().pieces > 1000);
	s.window.Data().Quit();
	CHECK(!s.Until([] { return false; }, SECOND_US) && !s.goes_on && !s.error.Any());
	s.window.End();
	CHECK(s.host.Status().last.reason == CloseReason::Left || s.host.Status().connection != 0);
	CHECK(s.window.Begin(Hidden("192.0.2.300", SECRET_FILE), s.error) == false && s.error.Any());
	s.window.End();
	return true;
}

// The sign for a weak network, from the network to the screen: it comes and goes with what is wrong there, the player can turn it off, and the title keeps its pads.
void WeakNetwork(const SessionSecret& secret) {
	const OwnFolder folder({});
	Relay           relay;
	Stage           s(secret, &relay);
	s.report = folder.path;
	if (!s.Begin()) {
		return;
	}
	const auto sign = [&] { return s.window.ThePages().Sign().w > 0; };
	CHECK(s.Until([&] { return s.window.TitleHasPads(); }));
	s.For(4 * SECOND_US);
	CHECK(!sign());
	uint32_t   changes = 0;
	bool       was     = false;
	const auto count   = [&] { changes += std::exchange(was, sign()) != was ? 1 : 0; };
	const auto until   = [&](bool is, uint64_t most_us) {
		return s.Until([&] {
			count();
			return sign() == is;
		}, most_us);
	};
	const uint64_t began = NowUs();
	relay.lose           = 100;
	CHECK(until(true, 9 * SECOND_US));
	const uint64_t came = NowUs();
	CHECK(s.window.ThePages().Alone() && s.window.TitleHasPads());
	s.Until([&] { count(); return false; }, 3 * SECOND_US);
	CHECK(sign() && changes == 1);
	auto settings  = s.window.Data().State().settings;
	settings.warns = false;
	s.window.Data().Set(settings);
	s.For(50000);
	CHECK(!sign());
	settings.warns = true;
	s.window.Data().Set(settings);
	s.For(50000);
	CHECK(sign());
	const uint64_t ends = NowUs();
	relay.lose          = 0;
	CHECK(until(false, 12 * SECOND_US));
	std::printf("one datagram of ten is lost: the sign comes after %.1f s, and goes %.1f s after that is over\n", static_cast<double>(came - began) / 1e6, static_cast<double>(NowUs() - ends) / 1e6);
	CHECK(came - began > 2 * SECOND_US && NowUs() - ends > 4 * SECOND_US);
	std::ifstream     file(folder.path / "report.txt");
	const std::string report {std::istreambuf_iterator<char>(file), {}};
	const auto        begins = report.find("weak network: begins. "), over = report.find("weak network: over after ");
	CHECK(begins != std::string::npos && over != std::string::npos && begins < over && report.find("% of the data lost)", begins) < over);
	CHECK(report.find("weak network: ", over + 1) == std::string::npos);
	std::printf("%s", begins < over && over != std::string::npos ? report.substr(begins, report.find('\n', over) + 1 - begins).c_str() : report.c_str());
}

// When the player is told that pictures come and none can be shown.
void WhenNoPicture() {
	constexpr uint64_t PICTURE = SECOND_US / 60;
	PictureSign        sign;
	uint64_t           now     = SECOND_US;
	uint32_t           refused = 0;
	const auto         come    = [&](uint32_t count) { // that cannot be shown
		for (uint32_t i = 0; i < count; i++) {
			sign.Look(now += PICTURE, ++refused);
		}
		return sign.Is();
	};
	CHECK(!come(59) && come(3));
	sign.Look(now += PICTURE, refused = 0); // one is shown
	CHECK(!sign.Is() && !come(50));
	refused = 0; // one was, between two looks
	CHECK(!come(49) && come(20));
	sign.Begin(); // another connection, and the screen counts on
	sign.Look(now += PICTURE, refused);
	CHECK(!sign.Is() && !come(50) && come(20));
	sign.Look(now += PICTURE, refused = 0);
	come(1);
	for (int i = 0; i < 300; i++) { // a title that stands still: no more of them come
		sign.Look(now += PICTURE, refused);
	}
	CHECK(!sign.Is() && come(1));
}

// The same from the host to the screen, and with the reason in the report. The connection stays, and the title keeps its pads.
void NoPicture(const SessionSecret& secret) {
	const OwnFolder folder({});
	Stage           s(secret);
	s.report = folder.path;
	if (!s.Begin()) {
		return;
	}
	const auto sign = [&] { return s.window.ThePages().Sign().w > 0; };
	CHECK(s.Until([&] { return s.window.TitleHasPads() && s.window.TheScreen().Figures().pictures > 5; }));
	auto settings  = s.window.Data().State().settings;
	settings.warns = false; // that is for the network
	s.window.Data().Set(settings);
	const uint32_t connection = s.window.Status().connection;
	const uint64_t began      = NowUs();
	s.spoils                  = true;
	CHECK(s.Until([&] { return sign(); }, 4 * SECOND_US) && NowUs() - began > SECOND_US);
	s.For(SECOND_US / 2);
	CHECK(sign() && s.window.TitleHasPads() && s.window.Status().connection == connection && s.window.TheScreen().Figures().lost == 0);
	s.spoils = false;
	CHECK(s.Until([&] { return !sign(); }, SECOND_US) && s.window.Status().connection == connection);
	std::ifstream     file(folder.path / "report.txt");
	const std::string report {std::istreambuf_iterator<char>(file), {}};
	const auto        at = report.find("pictures come and none can be shown: its pieces cannot be read. ");
	CHECK(at != std::string::npos && report.find("none can be shown", at + 40) == std::string::npos);
	std::printf("%s", at != std::string::npos ? report.substr(at, report.find('\n', at) + 1 - at).c_str() : report.c_str());
}

// Whom pads and keys are meant for, by what gamescope says.
void InputUnderGamescope() {
	constexpr uint32_t STEAM = 769, GAME = 3000000001, OTHER = 480, WINDOW = 0x400001;
	const GamescopeSays ours    = {.input_app = GAME, .shown_app = GAME, .window = WINDOW, .display = ":1"};
	const auto          changed = [&](const std::function<void(GamescopeSays&)>& how) {
		auto says = ours;
		how(says);
		return says;
	};
	const GamescopeSays menu   = changed([](auto& s) { s.input_app = STEAM; });
	const GamescopeSays nobody = changed([](auto& s) { s.input_app = 0; }); // the menu's window has no number
	const GamescopeSays home   = {.input_app = STEAM, .shown_app = STEAM, .window = 0x200001, .display = ":0"};
	const GamescopeSays other  = {.input_app = OTHER, .shown_app = OTHER, .window = 0x600001, .display = ":1"};
	MadeUpGamescope     made;
	GamescopeFocus      focus;
	const auto          look = [&](const GamescopeSays& says) {
		made.says = says;
		return focus.Look(WINDOW);
	};
	CHECK(focus.Look(WINDOW) == InputOf::App); // there is no gamescope
	focus.Begin(made.Root(), ":1");
	// As long as it has not shown this window nobody knows that it is the right one.
	for (const auto& says: {GamescopeSays {}, home, other}) {
		CHECK(look(says) == InputOf::App && !focus.Knows());
	}
	for (const auto& says: {menu, nobody}) { // the menu was open already when the app came
		focus.Begin(made.Root(), ":1");
		CHECK(look(says) == InputOf::Steam && focus.Knows());
	}
	focus.Begin(made.Root(), ":1");
	CHECK(look(ours) == InputOf::App && focus.Knows());
	CHECK(look(menu) == InputOf::Steam && look(ours) == InputOf::App && look(nobody) == InputOf::Steam && look(home) == InputOf::Steam && look(other) == InputOf::Other);
	CHECK(look(changed([](auto& s) { s.display = ":2"; })) == InputOf::Other); // the same number on another server is another window
	CHECK(look({}) == InputOf::App);                                          // it says nothing, or an older one has no such words
	look(menu);
	made.gone = true;
	CHECK(focus.Look(WINDOW) == InputOf::App && !focus.Knows()); // and nobody is locked out
	made.gone = false;
	CHECK(look(menu) == InputOf::App);
}

// Where an emulator would show the code.
class CodeScreen final: public PairingScreen {
public:
	void ShowCode(const char* code, const char*, uint32_t) override {
		const std::lock_guard lock(m_mutex);
		m_code = code;
	}
	void TakeAway(CodeGone) override {
		const std::lock_guard lock(m_mutex);
		m_code.clear();
	}
	void Paired(const KnownDevice&) override {}
	void Unpaired(const KnownDevice&) override {}

	std::string Code() {
		const std::lock_guard lock(m_mutex);
		return m_code;
	}

private:
	std::mutex  m_mutex;
	std::string m_code;
};

// The host of it, in this program or another one.
struct TheirEnd {
	std::function<std::string()> code;   // on its screen; empty: none
	std::function<void()>        unpair; // all devices
	std::function<bool()>        knows;  // that this device is on its list
};

// Without a secret: the player picks the system that was found and types the code that is on its screen, all with the keyboard; and then each end unpairs the
// other. `at`: the host's door.
bool PairsByHand(const std::string& asks_at, const std::string& at, const std::filesystem::path& keys, const TheirEnd& host) {
	AppWindow window;
	Error     error;
	Options   o = Hidden("", "");
	o.keys      = keys;
	o.asks_at   = asks_at;
	if (!window.Begin(o, error)) {
		std::printf("the window: %s\n", error.Text());
		return false;
	}
	const auto until = [&](const std::function<bool()>& is_so, uint64_t most_us = 10 * SECOND_US) {
		for (const uint64_t end = NowUs() + most_us; !is_so();) {
			if (NowUs() > end || !window.Step(error)) {
				return false;
			}
		}
		return true;
	};
	const auto rest = [&] { until([] { return false; }, 400000); }; // the pages take no press before it could be seen what it is for
	const auto type = [&](const std::string& text) {
		for (const char c: text) {
			PushKey(c == '0' ? SDL_SCANCODE_0 : static_cast<SDL_Scancode>(SDL_SCANCODE_1 + (c - '1')));
		}
		rest();
		PushKey(SDL_SCANCODE_RETURN);
	};
	const auto played = [&] { until([] { return false; }, 1500000); }; // whoever played until now is still pressing, and the pages take no press yet
	const auto press  = [&](SDL_Scancode key) {
		rest();
		PushKey(key);
	};
	const auto system    = [&] { return window.Data().State().systems.size() == 1 ? window.Data().State().systems[0] : SystemInfo {}; };
	const auto where     = [&] { return window.ThePages().Where(); };
	const auto connected = [&] { return window.Status().link == LinkStep::Connected; };
	std::string last; // code
	const auto  code_is_there = [&] { return where() == Page::Code && !host.code().empty() && host.code() != last; };
	const auto  is_paired     = [&] { return where() != Page::Code && system().paired && !system().unpaired_there && host.knows(); };

	CHECK(until([&] { return !system().id.empty(); }) && !system().paired && system().here && window.Data().State().may_pair && system().address == at);
	press(SDL_SCANCODE_RETURN); // the system has the focus
	CHECK(until(code_is_there));
	last              = host.code();
	std::string wrong = last;
	wrong[0]          = wrong[0] == '9' ? '0' : static_cast<char>(wrong[0] + 1);
	rest();
	type(wrong);
	CHECK(until([&] { return window.Data().State().pairing == PairingStep::WrongCode; }) && where() == Page::Code);
	const auto right_code = [&] {
		CHECK(until(code_is_there));
		rest();
		last = host.code();
		type(last);
	};
	right_code();
	CHECK(until(is_paired) && system().last_seen_days == 0);
	CHECK(until(connected)); // without another press

	// The host removes this device: told at once, and paired again from there.
	const auto paired_again = [&] {
		CHECK(until([&] { return window.ThePages().Asked() == Question::Problem; }) && window.Data().State().problem == Problem::Unpaired);
		CHECK(system().paired && system().unpaired_there && !host.knows());
		played();
		press(SDL_SCANCODE_RETURN); // "Pair again"
		right_code();
		CHECK(until(is_paired));
	};
	host.unpair();
	paired_again();
	CHECK(until(connected));

	// Unpaired here, while it is connected. The host knows it then, and the system is there as a new one.
	window.Data().ShowPages();
	CHECK(until([&] { return where() == Page::Library; }));
	press(SDL_SCANCODE_ESCAPE);
	CHECK(until([&] { return where() == Page::Systems; }));
	press(SDL_SCANCODE_DELETE);
	CHECK(until([&] { return window.ThePages().Asked() == Question::Unpair; }));
	press(SDL_SCANCODE_RIGHT);
	press(SDL_SCANCODE_RETURN);
	CHECK(until([&] { return !host.knows() && !system().id.empty() && !system().paired; }) && window.Data().State().link == LinkStep::None);
	played();
	press(SDL_SCANCODE_RETURN);
	right_code();
	CHECK(until(is_paired));
	window.End();

	// The next start knows it, and goes there by itself when it is told the address.
	o.connect = at;
	CHECK(window.Begin(o, error) && until(connected));
	window.End();

	// Removed at the host while the app is not there: it is hung up on, and that is what it says.
	host.unpair();
	Sleeper sleeper;
	for (const uint64_t end = NowUs() + 5 * SECOND_US; host.knows() && NowUs() < end;) {
		sleeper.Until(NowUs() + 10000);
	}
	CHECK(!host.knows() && window.Begin(o, error));
	paired_again();
	CHECK(until(connected));
	window.End();
	return true;
}

void Paired() {
	const auto folder = std::filesystem::temp_directory_path() / ("kytylink-window-" + std::to_string(NowUs()));
	std::filesystem::create_directories(folder / "app");
	{
		CodeScreen   screen;
		HostPairing  pairing;
		HostSession  host;
		Announcer    announcer;
		HostSettings settings {.pairing = &pairing};
		Error        error;
		settings.doors[0] = Address::Loopback(Family::V4, 0);
		CHECK(pairing.Begin({folder / "key", folder / "devices"}, "System", screen, error) && host.Begin(settings, {.width = 1280, .height = 720}, error));
		CHECK(announcer.Begin({.key = pairing.Shown(), .name = {'S', 'y', 's', 't', 'e', 'm'}, .port = host.Door(0).port, .only = Address::Loopback(Family::V4, 0)}, error));
		const TheirEnd their {.code   = [&] { return screen.Code(); },
		                      .unpair = [&] {
			                      for (const auto& device: pairing.Devices()) {
				                      CHECK(pairing.Remove(device.key, error));
			                      }
		                      },
		                      .knows = [&] { return !pairing.Devices().empty(); }};
		CHECK(PairsByHand(AddressText(announcer.Local()).data(), AddressText(host.Door(0)).data(), folder / "app", their));
	}
	std::error_code ignored;
	std::filesystem::remove_all(folder, ignored);
}

// Against made_up_host, which writes to one file and is told from another what to do.
int PairsWith(const char* asks_at, const char* at, const char* log, const char* commands, const char* keys) {
	const auto last = [log](const std::function<void(const std::string&)>& line_of) {
		std::ifstream in(log);
		for (std::string line; std::getline(in, line);) {
			line_of(line);
		}
	};
	const TheirEnd their {.code = [&] { // "code 012345, ...", the last one, unless it is gone
		                      std::string code;
		                      last([&](const std::string& line) { code = line.starts_with("code ") ? line.substr(5, 6) : line.starts_with("the code is gone") ? "" : code; });
		                      return code;
	                      },
	                      .unpair = [&] { std::ofstream(commands, std::ios::app) << "unpair\n"; },
	                      .knows  = [&] {
                              bool knows = false;
                              last([&](const std::string& line) { knows = line.starts_with("paired with") || (knows && !line.starts_with("unpaired")); });
                              return knows;
                          }};
	CHECK(PairsByHand(asks_at, at, keys, their));
	return Result();
}

// What is on the screen, as files to look at.
int Photographs(const SessionSecret& secret, const std::string& folder) {
	Relay relay;
	Stage s(secret, &relay);
	s.sends = false;
	if (!s.Begin()) {
		return 1;
	}
	s.window.TheScreen().Set({.memory_width = 640, .memory_height = 360, .copies = true});
	const auto save = [&](const char* name) {
		s.For(300000);
		std::vector<uint8_t> rgba;
		uint32_t             width = 0, height = 0;
		CHECK(s.window.TheScreen().Pixels(rgba, width, height));
		SDL_Surface* picture = SDL_CreateSurfaceFrom(static_cast<int>(width), static_cast<int>(height), SDL_PIXELFORMAT_ABGR8888, rgba.data(), static_cast<int>(width * 4));
		CHECK(SDL_SaveBMP(picture, (folder + "/" + name + ".bmp").c_str()));
		SDL_DestroySurface(picture);
	};
	save("1-connecting");
	CHECK(s.Until([&] { return s.window.Status().link == LinkStep::Connected; }));
	save("2-loading");
	s.sends = true;
	CHECK(s.Until([&] { return s.window.TitleHasPads(); }));
	save("3-title");
	relay.lose = 100;
	CHECK(s.Until([&] { return s.window.ThePages().Sign().w > 0; }));
	save("3-title-weak-network");
	relay.lose = 0;
	s.window.Data().OpenPanel();
	s.For(SECOND_US);
	save("4-panel");
	s.window.Data().ShowPages();
	save("5-library");
	s.window.Data().Continue();
	s.sends = false;
	s.host.End({.reason = CloseReason::TitleEnded});
	save("6-ended");
	return Result();
}

#ifdef __linux__

// made_up_service in another process: it is told by lines and says others.
class TheirService {
public:
	TheirService(const std::string& program, const std::filesystem::path& keys, const std::string& at, const std::string& tells_at): m_log(keys / "said") {
		std::vector<std::string> words = {program, "--keys", keys.string(), "--titles", "300", "--each", "--at", at, "--tells-at", tells_at, "--host-word", "--size", "--host-word", "640x360"};
		std::vector<char*>       pointers;
		for (auto& w: words) {
			pointers.push_back(w.data());
		}
		pointers.push_back(nullptr);
		std::array<int, 2>         in = {-1, -1};
		posix_spawn_file_actions_t files;
		CHECK(pipe2(in.data(), O_CLOEXEC) == 0 && posix_spawn_file_actions_init(&files) == 0);
		posix_spawn_file_actions_adddup2(&files, in[0], 0);
		posix_spawn_file_actions_addopen(&files, 1, m_log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
		CHECK(posix_spawn(&m_process, program.c_str(), &files, nullptr, pointers.data(), environ) == 0);
		posix_spawn_file_actions_destroy(&files);
		close(in[0]);
		m_in = in[1];
	}
	~TheirService() { End(SIGTERM); }
	TheirService(const TheirService&)            = delete;
	TheirService& operator=(const TheirService&) = delete;

	void End(int how) {
		if (m_process > 0) {
			kill(m_process, how);
			waitpid(m_process, nullptr, 0);
			close(m_in);
			m_process = 0;
		}
	}
	void Tell(const std::string& line) const { CHECK(write(m_in, (line + "\n").data(), line.size() + 1) == static_cast<ssize_t>(line.size() + 1)); }
	// The code that is on its screen; empty: none.
	[[nodiscard]] std::string Code() const {
		std::ifstream in(m_log);
		std::string   code;
		for (std::string line; std::getline(in, line);) {
			code = line.starts_with("code ") ? line.substr(5, 6) : line.starts_with("the code is gone") ? "" : code;
		}
		return code;
	}

private:
	std::filesystem::path m_log;
	pid_t                 m_process = 0;
	int                   m_in      = -1;
};

std::string FreePlace() {
	TcpSocket some;
	Error     error;
	CHECK(some.Listen(Address::Loopback(Family::V4, 0), error));
	return AddressText(some.Local()).data();
}

// A player with one way of input, before the hidden app.
class Hand {
public:
	Hand(AppWindow& window, By way): m_window(window), m_way(way) {
		if (way == By::Pad) {
			m_pad = std::make_unique<VirtualPad>();
		}
	}

	bool Until(const std::function<bool()>& is_so, uint64_t most_us = 15 * SECOND_US) {
		for (const uint64_t end = NowUs() + most_us; !is_so();) {
			if (NowUs() > end || !m_window.Step(m_error)) {
				return false;
			}
		}
		return true;
	}
	void For(uint64_t us) {
		Until([] { return false; }, us);
	}
	[[nodiscard]] const Element* Find(uint64_t key) const {
		for (const auto& e: m_window.ThePages().Elements()) {
			if (e.key == key && e.top && !e.by_pointer) {
				return &e;
			}
		}
		return nullptr;
	}
	// Goes there and presses.
	bool Press(uint64_t key) {
		if (!Until([&] { return Find(key) != nullptr; })) {
			return false;
		}
		For(400000); // the pages take no press before it could be seen what it is for
		if (m_way == By::Pointer) {
			const Rect  r = m_window.ThePages().Shown(*Find(key));
			const float s = m_window.ThePages().Scale();
			for (const float off: {20.0f, 0.0f}) {
				SDL_Event e = {};
				e.type      = SDL_EVENT_MOUSE_MOTION;
				e.motion.x  = r.CentreX() * s + off;
				e.motion.y  = r.CentreY() * s;
				SDL_PushEvent(&e);
				For(300000);
			}
			SDL_Event e    = {};
			e.type         = SDL_EVENT_MOUSE_BUTTON_DOWN;
			e.button.button = SDL_BUTTON_LEFT;
			e.button.down  = true;
			e.button.x     = r.CentreX() * s;
			e.button.y     = r.CentreY() * s;
			SDL_PushEvent(&e);
			For(50000);
			return true;
		}
		for (int step = 0; step < 40; step++) {
			const auto& all = m_window.ThePages().Elements();
			const int   f   = m_window.ThePages().Focus();
			const auto* to  = Find(key);
			if (f < 0 || to == nullptr) {
				return false;
			}
			const auto& here = all[static_cast<size_t>(f)];
			if (here.key == key) {
				Tap(SDL_SCANCODE_RETURN, SDL_GAMEPAD_BUTTON_SOUTH);
				return true;
			}
			const bool beside = to->rect.y < here.rect.Bottom() && here.rect.y < to->rect.Bottom();
			if (beside) {
				to->rect.x > here.rect.x ? Tap(SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) : Tap(SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
			} else {
				to->rect.y > here.rect.y ? Tap(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN) : Tap(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
			}
		}
		return false;
	}
	// The panel over the title. A mouse is the title's then, so whoever has nothing else gets it as in a headset, by the controller's chord, which does the same as this.
	void OpenPanel() {
		if (m_way == By::Pointer) {
			m_window.Data().OpenPanel();
		} else if (m_way == By::Keys) {
			PushKey(SDL_SCANCODE_ESCAPE);
		} else {
			m_pad->Set(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
			m_pad->Set(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
			For(60000);
			m_pad->Set(SDL_GAMEPAD_BUTTON_BACK, true);
			For(60000);
			for (const auto b: {SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}) {
				m_pad->Set(b, false);
			}
		}
	}

private:
	void Tap(SDL_Scancode key, SDL_GamepadButton button) {
		if (m_way == By::Keys) {
			PushKey(key);
		} else {
			m_pad->Set(button, true);
			For(40000);
			m_pad->Set(button, false);
		}
		For(60000);
	}

	AppWindow&                  m_window;
	By                          m_way;
	std::unique_ptr<VirtualPad> m_pad;
	Error                       m_error;
};

// Start, see, leave, come back and close.
void OnceThrough(AppWindow& window, By way) {
	std::printf("with %s\n", way == By::Pad ? "a pad" : way == By::Keys ? "the keys" : "a pointer");
	std::fflush(stdout);
	Hand        hand(window, way);
	const auto& state  = window.Data().State();
	const auto  pages  = [&](Page page) { return hand.Until([&] { return !window.ThePages().Alone() && window.ThePages().Where() == page && window.ThePages().Asked() == Question::None; }); };
	const auto  answer = [](Text text) { return KeyOf(Act::Answer, static_cast<int>(text)); };
	bool        starting = false;
	CHECK(pages(Page::Library) && state.step == TitleStep::None && hand.Press(KeyOf(Act::PickTitle, 0, "MADE00011")));
	CHECK(hand.Until([&] {
		starting = starting || window.ThePages().Asked() == Question::Starting;
		return window.TitleHasPads();
	}));
	const uint32_t connection = window.Status().connection;
	CHECK(starting && state.title == "MADE00011" && state.step == TitleStep::Running && window.ThePages().Alone());
	hand.For(300000);
	hand.OpenPanel();
	CHECK(pages(Page::Panel) && hand.Press(KeyOf(Act::ToPages)) && pages(Page::Library) && !window.TitleHasPads());
	CHECK(hand.Press(KeyOf(Act::PickRunning)) && hand.Press(answer(Text::Continue)) && hand.Until([&] { return window.TitleHasPads(); }) && window.Status().connection == connection);
	hand.For(300000);
	hand.OpenPanel();
	CHECK(pages(Page::Panel) && hand.Press(KeyOf(Act::ToPages)) && pages(Page::Library) && hand.Press(KeyOf(Act::PickRunning)) && hand.Press(answer(Text::CloseGame)));
	CHECK(hand.Until([&] { return window.ThePages().Asked() == Question::CloseGame; }) && hand.Press(answer(Text::Close)));
	CHECK(hand.Until([&] { return state.step == TitleStep::None; }) && state.link == LinkStep::Connected && window.Status().link == LinkStep::None);
	hand.For(3200000); // so long the service starts no other; and nothing is said of what the player has done himself
	CHECK(state.problem == Problem::None && window.ThePages().Where() == Page::Library && window.ThePages().Asked() == Question::None);
}

// The app is started while a title runs: the library comes, and the player goes to the title or not.
void PickedWhileItRuns(AppWindow& window, const Options& options, By way) {
	std::printf("picked while a title runs, with %s\n", way == By::Pad ? "a pad" : way == By::Keys ? "the keys" : "a pointer");
	std::fflush(stdout);
	const auto answer = [](Text text) { return KeyOf(Act::Answer, static_cast<int>(text)); };
	const auto begin  = [&] {
		Error error;
		window.End();
		CHECK(window.Begin(options, error));
	};
	{
		Hand hand(window, By::Keys);
		window.Data().Start("MADE00011", false, "");
		CHECK(hand.Until([&] { return window.TitleHasPads(); }, 20 * SECOND_US));
	}
	begin();
	Hand        hand(window, way);
	const auto& state = window.Data().State();
	CHECK(hand.Until([&] { return state.systems.size() == 1 && state.systems[0].here; }) && hand.Press(KeyOf(Act::PickBox, 0, state.systems[0].id)));
	bool seen = false;
	CHECK(hand.Until([&] {
		seen = seen || window.ThePages().Alone() || window.Status().link != LinkStep::None;
		return state.link == LinkStep::Connected && state.step == TitleStep::Running && state.titles.size() == 300;
	}));
	hand.Until([&] { return seen = seen || window.ThePages().Alone() || window.Status().link != LinkStep::None; }, 2 * SECOND_US);
	CHECK(!seen && window.ThePages().Where() == Page::Library && state.title == "MADE00011" && !state.title_seen);
	CHECK(hand.Press(KeyOf(Act::PickRunning)) && hand.Press(answer(Text::Play)) && hand.Until([&] { return window.TitleHasPads(); }) && state.title_seen);
	// To disconnect ends neither the title nor the app, and nobody connects again but the player.
	hand.For(300000);
	hand.OpenPanel();
	CHECK(hand.Until([&] { return window.ThePages().Where() == Page::Panel; }) && hand.Press(KeyOf(Act::AskDisconnect, 1)) && hand.Press(answer(Text::Disconnect)));
	const auto apart = [&] { return state.link == LinkStep::None && window.Status().link == LinkStep::None && window.Library().Status().link == LinkStep::None && window.ThePages().Where() == Page::Systems; };
	CHECK(hand.Until(apart, SECOND_US) && !hand.Until([&] { return !apart(); }, 3 * SECOND_US) && state.problem == Problem::None);
	CHECK(hand.Press(KeyOf(Act::PickBox, 0, state.systems[0].id)) && hand.Until([&] { return state.link == LinkStep::Connected && state.step == TitleStep::Running; }));
	CHECK(state.title == "MADE00011" && state.title_seen && window.Status().link == LinkStep::None && window.ThePages().Where() == Page::Library);
	CHECK(hand.Press(KeyOf(Act::PickRunning)) && hand.Press(answer(Text::CloseGame)) && hand.Press(answer(Text::Close)));
	CHECK(hand.Until([&] { return state.step == TitleStep::None; }) && state.problem == Problem::None);
	hand.For(3200000);
}

// How a title ends by itself, and the service.
void WhatCanHappen(AppWindow& window, std::unique_ptr<TheirService>& service, const std::function<std::unique_ptr<TheirService>()>& again) {
	Hand        hand(window, By::Keys);
	auto&       data  = window.Data();
	const auto& state = data.State();
	const auto  ended = [&](Problem problem, const char* title, const char* note = "") {
		CHECK(hand.Until([&] { return state.problem != Problem::None; }, 30 * SECOND_US));
		if (state.problem != problem || state.problem_title != title || state.problem_note != note) {
			std::printf("said: %d, \"%s\", \"%s\"\n", static_cast<int>(state.problem), state.problem_title.c_str(), state.problem_note.c_str());
			CHECK(!"the words for it");
		}
		CHECK(state.link == LinkStep::Connected && window.ThePages().Asked() == Question::Problem);
		data.DismissProblem();
		hand.For(3200000);
	};
	const auto seen = [&] { return hand.Until([&] { return window.TitleHasPads(); }, 20 * SECOND_US); };
	std::printf("how titles end\n");
	std::fflush(stdout);
	const auto* away = hand.Find(KeyOf(Act::PickTitle, 0, "MADE00008"));
	CHECK(away != nullptr && !away->enabled && away->note == "Missing");
	data.Start("MADE00002", false, "");
	CHECK(seen());
	ended(Problem::TitleCrashed, "Made-up: crash");
	data.Start("MADE00003", false, "");
	ended(Problem::Ended, "Made-up: memory", "Out of memory");
	data.Start("MADE00011", false, "");
	CHECK(seen());
	service->Tell("stop"); // by somebody at the system
	ended(Problem::TitleStopped, std::string(state.titles[10].name).c_str());
	data.Start("MADE00011", false, "");
	CHECK(seen());
	service->Tell("quit"); // by its player: the library, and not a word
	CHECK(hand.Until([&] { return state.step == TitleStep::None; }));
	CHECK(!hand.Until([&] { return state.problem != Problem::None || window.ThePages().Asked() != Question::None; }, 5 * SECOND_US));
	CHECK(state.link == LinkStep::Connected && window.Status().link == LinkStep::None && window.ThePages().Where() == Page::Library && !window.ThePages().Alone());
	data.Start("MADE00007", false, "");
	CHECK(hand.Until([&] { return state.problem == Problem::NotStarted; }) && state.problem_title == "Made-up: other" && state.title == "OTHER00001" && window.Status().link == LinkStep::None);
	data.DismissProblem();
	hand.For(SECOND_US);
	CHECK(window.Status().link == LinkStep::None);
	data.CloseTitle("OTHER00001");
	CHECK(hand.Until([&] { return state.step == TitleStep::None; }) && state.problem == Problem::None);
	hand.For(3200000);
	data.Start("MADE00012", false, ""); // it runs at the TV alone. That is said, and it is closed from the library
	CHECK(hand.Until([&] { return state.problem == Problem::TvOnly; }) && state.problem_title == "Made-up: tv-only" && state.step == TitleStep::Running && state.tv_only);
	data.DismissProblem();
	CHECK(hand.Until([&] { return window.ThePages().Asked() == Question::None && window.ThePages().Where() == Page::Library && !window.ThePages().Alone(); }) && window.Status().link == LinkStep::None);
	const auto answer = [](Text text) { return KeyOf(Act::Answer, static_cast<int>(text)); };
	CHECK(hand.Press(KeyOf(Act::PickRunning)) && hand.Until([&] { return hand.Find(answer(Text::Play)) != nullptr; }) && !hand.Find(answer(Text::Play))->enabled);
	CHECK(hand.Press(answer(Text::CloseGame)) && hand.Press(answer(Text::Close)) && hand.Until([&] { return state.step == TitleStep::None; }) && state.problem == Problem::None && !state.tv_only);
	hand.For(3200000);
	data.Start("MADE00004", false, ""); // hangs after five seconds
	CHECK(seen() && hand.Until([&] { return !data.ShowsTitle(); }));
	data.CloseTitle("MADE00004");
	CHECK(hand.Until([&] { return window.ThePages().Asked() == Question::NoAnswer; }, 20 * SECOND_US));
	data.EndTitle("MADE00004");
	CHECK(hand.Until([&] { return state.step == TitleStep::None; }) && state.problem == Problem::None);
	hand.For(3200000);
	CHECK(state.problem == Problem::None);

	std::printf("what becomes of the service\n");
	std::fflush(stdout);
	const std::string name = ThisSystem::DeviceName();
	service->Tell("may-not " + name);
	CHECK(hand.Until([&] { return !state.may_start; }) && !hand.Find(KeyOf(Act::PickTitle, 0, "MADE00011"))->enabled);
	service->Tell("may " + name);
	CHECK(hand.Until([&] { return state.may_start; }));
	data.Start("MADE00011", false, "");
	CHECK(seen());
	const uint32_t connection = window.Status().connection;
	service->End(SIGKILL);
	CHECK(hand.Until([&] { return state.service_away; }, 3 * SECOND_US));
	const uint64_t taken = window.Pictures().taken;
	hand.For(SECOND_US);
	CHECK(window.TitleHasPads() && window.Pictures().taken > taken + 5 && state.problem == Problem::None);
	service = again();
	CHECK(hand.Until([&] { return !state.service_away && state.step == TitleStep::Running; }, 20 * SECOND_US));
	hand.For(SECOND_US);
	CHECK(window.TitleHasPads() && window.Status().connection == connection && state.title == "MADE00011");
	data.ShowPages();
	data.CloseTitle("MADE00011");
	CHECK(hand.Until([&] { return state.step == TitleStep::None; }) && state.problem == Problem::None && state.link == LinkStep::Connected);
}

// A window goes into the headset for a title that is for one, as a service says it, and comes back. Its session with the host is opened once, and has the headset from the start.
void IntoAHeadset(const Options& options) {
	constexpr uint64_t PATIENT_US = 120 * SECOND_US; // the title makes its pictures at its start, and those for both eyes take a processor 15 s
	std::printf("a title for a headset\n");
	std::fflush(stdout);
	MadeUpHeadset headset({.rate = 90});
	AppWindow     window(MadeUpHeadset::Way());
	Error         error;
	CHECK(window.Begin(options, error));
	Hand        hand(window, By::Keys);
	auto&       data  = window.Data();
	const auto& state = data.State();
	CHECK(hand.Until([&] { return state.systems.size() == 1 && state.systems[0].here; }));
	data.Connect(state.systems[0].id);
	CHECK(hand.Until([&] { return state.link == LinkStep::Connected && state.titles.size() == 300; }));
	hand.For(3200000); // (a title has just been closed)
	const auto closes = [&](const char* title) {
		data.CloseTitle(title);
		CHECK(hand.Until([&] { return state.step == TitleStep::None && !window.InHeadset(); }) && state.problem == Problem::None && !headset.IsRunning());
		hand.For(3200000);
		CHECK(window.ThePages().Where() == Page::Library && window.Status().link == LinkStep::None);
	};
	for (uint32_t round = 1; round <= 2; round++) {
		data.Start("MADE00010", true, "");
		CHECK(hand.Until([&] { return window.TitleHasPads() && window.InHeadset() && headset.Layers().size() == 1 && headset.Layers()[0].around; }, PATIENT_US));
		CHECK(state.problem == Problem::None && headset.Sessions() == round && window.Status().headset && window.Status().agreed.eyes && window.Status().connection == round * 2 - 1);
		closes("MADE00010");
		data.Start("MADE00011", false, ""); // a flat one
		CHECK(hand.Until([&] { return window.TitleHasPads(); }, PATIENT_US) && !window.InHeadset() && !window.Status().headset && headset.Sessions() == round && window.Status().connection == round * 2);
		closes("MADE00011");
	}
	window.End();
	CHECK(headset.Broken().empty());
}

int WithTheirService(const std::string& program) {
	const auto folder = std::filesystem::temp_directory_path() / ("kytylink-window-" + std::to_string(NowUs()));
	std::filesystem::create_directories(folder / "app");
	std::filesystem::create_directories(folder / "host");
	std::string at       = FreePlace();
	std::string tells_at = FreePlace();
	const auto  start    = [&] { return std::make_unique<TheirService>(program, folder / "host", at, tells_at); };
	auto        service  = start();
	{
		AppWindow window;
		Error     error;
		Options   o = Hidden("", "");
		o.keys      = folder / "app";
		o.asks_at   = tells_at;
		if (!window.Begin(o, error)) {
			std::printf("the window: %s\n", error.Text());
			return 77;
		}
		const auto& state = window.Data().State();
		const auto  icons = [&] { return window.ThePages().TitlePictures().Count() >= 14; };
		{
			Hand hand(window, By::Keys);
			CHECK(hand.Until([&] { return state.systems.size() == 1; }) && hand.Press(KeyOf(Act::PickBox, 0, state.systems[0].id)));
			CHECK(hand.Until([&] { return !service->Code().empty(); }));
			hand.For(400000);
			for (const char c: service->Code()) {
				PushKey(c == '0' ? SDL_SCANCODE_0 : static_cast<SDL_Scancode>(SDL_SCANCODE_1 + (c - '1')));
			}
			hand.For(400000);
			PushKey(SDL_SCANCODE_RETURN);
			CHECK(hand.Until([&] { return state.link == LinkStep::Connected && state.titles.size() == 300; }) && state.has_service && state.may_start && !window.ThePages().Alone());
			CHECK(hand.Until(icons) && hand.Until([&] { return window.ThePages().Behind().Here().picture != nullptr; }));
			std::printf("%u pictures were asked for\n", window.Library().Asked());
			CHECK(window.Library().Asked() >= 15 && window.Library().Asked() < 40); // those that are seen, and not all
		}
		for (const By way: {By::Keys, By::Pad, By::Pointer}) {
			OnceThrough(window, way);
		}
		for (const By way: {By::Keys, By::Pad, By::Pointer}) {
			PickedWhileItRuns(window, o, way);
		}
		{
			Hand hand(window, By::Keys);
			CHECK(hand.Until(icons));
		}
		WhatCanHappen(window, service, start);
		window.End();
		IntoAHeadset(o);

		// The next start, and the system is somewhere else: the pictures are here already.
		service->End(SIGTERM);
		at      = FreePlace();
		service = start();
		CHECK(window.Begin(o, error));
		Hand hand(window, By::Keys);
		CHECK(hand.Until([&] { return window.Data().State().systems.size() == 1 && window.Data().State().systems[0].here && window.Data().State().systems[0].address == at; }));
		CHECK(hand.Press(KeyOf(Act::PickBox, 0, window.Data().State().systems[0].id)) && hand.Until([&] { return window.Data().State().titles.size() == 300 && window.ThePages().TitlePictures().Count() >= 14; }));
		CHECK(hand.Until([&] { return window.ThePages().Behind().Here().picture != nullptr; }) && window.Library().Asked() == 0);
		service->Tell("off");
		CHECK(hand.Until([&] { return window.Data().State().problem == Problem::Lost; }) && window.Data().State().problem_note == "Switched off" && window.Data().State().link == LinkStep::None);
		window.Data().DismissProblem();
		CHECK(!std::filesystem::is_empty(folder / "app" / "art"));
		window.Data().Unpair(window.Data().State().systems[0].id);
		CHECK(hand.Until([&] { return std::filesystem::is_empty(folder / "app" / "art"); }));
		window.End();
	}
	service.reset();
	std::error_code ignored;
	std::filesystem::remove_all(folder, ignored);
	return Result();
}

#endif

int Against(const char* address, const char* secret, int presses) {
	AppWindow window;
	Error     error;
	if (!window.Begin(Hidden(address, secret), error)) {
		std::printf("%s\n", error.Text());
		return 1;
	}
	{
		const VirtualPad pad;
		const auto       until = [&](const std::function<bool()>& is_so, uint64_t most_us) {
			for (const uint64_t end = NowUs() + most_us; !is_so();) {
				if (NowUs() > end || !window.Step(error)) {
					return false;
				}
			}
			return true;
		};
		CHECK(until([&] { return window.TitleHasPads(); }, 40 * SECOND_US));
		until([] { return false; }, 500000);
		std::vector<uint64_t> on, off;
		for (int i = 0; i < presses; i++) {
			for (const bool down: {true, false}) {
				const uint32_t before = pad.turns;
				const uint64_t at     = NowUs();
				pad.Set(SDL_GAMEPAD_BUTTON_SOUTH, down);
				if (until([&] { return pad.turns != before; }, SECOND_US)) {
					(down ? on : off).push_back(pad.turned_us - at);
				}
				until([] { return false; }, 70000 + static_cast<uint64_t>(i) * 7919 % 17000); // not in step with the host's pictures
			}
		}
		for (auto* list: {&on, &off}) {
			std::sort(list->begin(), list->end());
			CHECK(list->size() == static_cast<size_t>(presses));
			if (!list->empty()) {
				std::printf("%s: %zu of %d came back, after %.1f ms in the middle, %.1f at most\n", list == &on ? "pressed, and it shakes" : "let go, and it rests",
				            list->size(), presses, static_cast<double>((*list)[list->size() / 2]) / 1000, static_cast<double>(list->back()) / 1000);
			}
		}
		// The host hears of the menu, or does not know the message and goes on: the same connection, and the pad is as good as before.
		MadeUpGamescope gamescope {{.input_app = 769, .shown_app = 5}};
		const uint32_t  connection = window.Status().connection;
		const uint64_t  taken      = window.Pictures().taken;
		window.PretendGamescope(gamescope.Root());
		CHECK(until([&] { return !window.TitleHasPads(); }, SECOND_US));
		until([] { return false; }, SECOND_US);
		gamescope.says.input_app = 5;
		CHECK(until([&] { return window.TitleHasPads(); }, SECOND_US));
		const uint32_t turns = pad.turns;
		until([] { return false; }, 200000);
		pad.Set(SDL_GAMEPAD_BUTTON_SOUTH, true);
		CHECK(until([&] { return pad.turns != turns; }, SECOND_US));
		pad.Set(SDL_GAMEPAD_BUTTON_SOUTH, false);
		until([] { return false; }, 500000);
		CHECK(window.Status().connection == connection && connection != 0 && window.Pictures().taken > taken);
		std::printf("Steam's menu opened and closed: connection %u before and %u after\n", connection, window.Status().connection);
	}
	window.End();
	return Result();
}

} // namespace

int main(int argc, char** argv) {
	NoErrorWindows();
	if (argc >= 4 && std::strcmp(argv[1], "against") == 0) {
		return Against(argv[2], argv[3], argc > 4 ? std::atoi(argv[4]) : 50);
	}
	if (argc == 7 && std::strcmp(argv[1], "pairs") == 0) {
		return PairsWith(argv[2], argv[3], argv[4], argv[5], argv[6]);
	}
#ifdef __linux__
	if (argc == 3 && std::strcmp(argv[1], "library") == 0) {
		if (MadeUpCoder coder; !coder.Begin()) {
			std::printf("no graphics card to test it with\n");
			return 77;
		}
		return WithTheirService(argv[2]);
	}
#endif
	if (argc == 2 && std::strcmp(argv[1], "pointer") == 0) {
		ThePointer();
		PointerInTheApp();
		return Result();
	}
	if (argc == 2 && std::strcmp(argv[1], "still") == 0) {
		StillPage();
		return Result();
	}
	if (argc == 2 && std::strcmp(argv[1], "opens") == 0) { // (only where windows can be made)
		if (MadeUpCoder coder; !coder.Begin()) {
			std::printf("no graphics card to test it with\n");
			return 77;
		}
		SessionSecret secret;
		MakeSecret(secret);
		CHECK(Whole(secret));
		std::filesystem::remove(SECRET_FILE);
		FullScreen();
		InGamingMode();
		StillPage(); // (here it has a window, and its images)
		return Result();
	}
	TheOptions();
	TheData();
	TheLibrary();
	TheScreen();
	TheHeadset();
	TheSettings();
	ThePanel();
	TheFeed();
	ThePointer();
	SessionSecret secret;
	MakeSecret(secret);
	if (argc == 3 && std::strcmp(argv[1], "pictures") == 0) {
		const int result = Photographs(secret, argv[2]);
		std::filesystem::remove(SECRET_FILE);
		return result;
	}
	if (!Whole(secret) && g_failed == 0) {
		std::printf("no graphics card to test the whole with\n");
		std::filesystem::remove(SECRET_FILE);
		return 77;
	}
	InSteam();
	ANewerVersion();
	FullScreen();
	InGamingMode();
	SaidOfFullColour();
	StillPage();
	PointerInTheApp();
	OutsideSteam();
	WeakNetwork(secret);
	WhenNoPicture();
	InputUnderGamescope();
	NoPicture(secret);
	std::filesystem::remove(SECRET_FILE);
	Paired();
	return Result();
}
