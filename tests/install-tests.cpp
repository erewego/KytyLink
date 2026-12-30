// "kytylink --install" and "--remove" without their window: a made-up home with made-up packages, and a made-up Steam that runs, as on a Steam Frame.
#include "app/system/install.h"
#include "app/system/steamShortcuts.h"

#include "pads-check.h"

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace KytyLink;
using namespace std::string_literals;
namespace fs = std::filesystem;

namespace {

constexpr uint64_t SECOND_US = 1000000;

std::string Read(const fs::path& file) {
	std::ifstream in(file, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), {}};
}

void Write(const fs::path& file, const std::string& bytes) {
	fs::create_directories(file.parent_path());
	std::ofstream(file, std::ios::binary) << bytes;
}

int  g_asked   = 0;
bool g_answers = true; // Steam does what it is asked

// A headset's Steam: it runs all the time, and takes a program when it is asked.
struct MadeUpHome {
	MadeUpHome() {
		home = fs::temp_directory_path() / ("kytylink-install-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		setenv("HOME", home.c_str(), 1);
		places.own          = home / ".local/share/kytylink";
		places.menu         = home / ".local/share/applications";
		places.asked        = home / "run/asked";
		places.steam.folder = home / ".local/share/Steam";
		places.steam.runs   = [] { return true; };
		places.steam.ask    = Ask;
		places.steam.lead   = LeadOn;
		places.steam.own    = places.own;
		fs::create_directories(places.own);
		fs::create_directories(home / "run");
		Write(places.own / "key", "the key");
		Write(places.own / "settings", "mbit 300\n");
		Write(Config() / "localconfig.vdf", "x");
		g_asked   = 0;
		g_answers = true;
	}
	~MadeUpHome() {
		std::error_code ignored;
		fs::remove_all(home, ignored);
	}
	static bool Ask(const SteamHere& here, Error& /*error*/) {
		g_asked++;
		g_answers ? Take(here.folder / "userdata/10/config/shortcuts.vdf", here.program.string()) : void();
		return true;
	}
	static void Take(const fs::path& file, const std::string& program, const std::string& name = "KytyLink") {
		SteamShortcuts list;
		CHECK(list.Read(Read(file)));
		// (As Steam does it: another one, whatever is there.)
		const std::string bytes = list.Bytes();
		const std::string entry = "\0"s + std::to_string(Entries(bytes)) + "\0\2appid\0"s + static_cast<char>(Entries(bytes) + 1) + "\0\0\x90\1AppName\0"s + name + "\0\1Exe\0\""s + program + "\"\0\x08"s;
		Write(file, bytes.substr(0, bytes.size() - 2) + entry + "\x08\x08");
	}
	static int Entries(const std::string& bytes) {
		int count = 0;
		for (size_t at = bytes.find("\1AppName\0"s); at != std::string::npos; at = bytes.find("\1AppName\0"s, at + 1)) {
			count++;
		}
		return count;
	}
	fs::path Package(const fs::path& at, const std::string& version) const {
		Write(at / "kytylink.sh", "#!/bin/sh\n# kytylink " + version + "\n");
		Write(at / "bin/kytylink", "program " + version);
		Write(at / "lib/kytylink/one", version);
		return at;
	}
	[[nodiscard]] fs::path    Config() const { return places.steam.folder / "userdata/10/config"; }
	[[nodiscard]] fs::path    List() const { return Config() / "shortcuts.vdf"; }
	[[nodiscard]] int         InSteam() const { return Entries(Read(List())); }
	[[nodiscard]] std::string Version() const { return Read(places.App() / "lib/kytylink/one"); }
	[[nodiscard]] bool        KeptAll() const { return Read(places.own / "key") == "the key" && Read(places.own / "settings") == "mbit 300\n"; }

	fs::path      home;
	InstallPlaces places;
};

// To its end; how many seconds that took.
int Run(Install& install) {
	int half = 0;
	for (; half < 200 && !install.IsOver(); half++) {
		install.Follow(SECOND_US + half * SECOND_US / 2);
	}
	CHECK(install.IsOver());
	return half / 2;
}

Install Of(const MadeUpHome& h, const std::string& version) {
	InstallPlaces places = h.places;
	places.package       = h.Package(h.places.own / "down.x1" / ("kytylink-" + version + "-frame"), version);
	return Install(places);
}

bool Says(const Install& install, const std::string& line, InstallLine::Is is) {
	for (const auto& l: install.Lines()) {
		if (l.text == line && l.is == is) {
			return true;
		}
	}
	return false;
}

void FreshThenTwiceThenNewer() {
	MadeUpHome h;
	int        turn = 0;
	for (const char* version: {"0.1.0", "0.1.0", "0.2.0"}) {
		auto install = Of(h, version);
		CHECK(install.Lines().size() == 1 && install.Lines()[0].text == "Installing" && !install.IsOver());
		Run(install);
		CHECK(!install.Failed() && install.Lines().size() == 2 && Says(install, "Installed", InstallLine::Is::Done) && Says(install, "Added to Steam", InstallLine::Is::Done));
		CHECK(install.Next() == "Start KytyLink from Steam.");
		CHECK(h.Version() == version && h.KeptAll() && h.InSteam() == 1 && g_asked == 1);
		CHECK(!fs::exists(h.places.own / "app-before") && !fs::exists(h.places.own / "down.x1" / ("kytylink-"s + version + "-frame")));
		CHECK(!fs::exists(h.places.asked));
		const auto starter = (h.places.App() / "kytylink.sh").string();
		CHECK(Read(h.List()).find('"' + starter + '"') != std::string::npos);
		const auto entry = Read(h.places.menu / "kytylink.desktop");
		CHECK(entry.find("\nExec=" + starter + "\n") != std::string::npos && entry.find("\nIcon=" + (h.places.own / "kytylink.png").string() + "\n") != std::string::npos);
		CHECK(Read(h.places.menu / "kytylink-remove.desktop").find("\nExec=" + starter + " --remove\n") != std::string::npos);
		CHECK(Read(h.places.own / "kytylink.png").starts_with("\x89PNG"));
		for (const char* picture: {"2415919105p.png", "2415919105.png", "2415919105_hero.png", "2415919105_logo.png"}) {
			CHECK(fs::exists(h.Config() / "grid" / picture));
		}
		turn++;
	}
	CHECK(turn == 3);
}

// Steam has it from an older folder: it is led on, and there is no second one.
void OlderEntry() {
	for (const char* old: {"kytylink-0.1.0-frame/kytylink.sh", "kytylink-0.1.0-frame/window.sh", ".local/share/kytylink/window.sh"}) {
		for (const bool gone: {false, true}) {
			MadeUpHome h;
			const auto at = h.home / old;
			gone ? void() : Write(at, "#!/bin/sh\nexec \"${0%/*}/kytylink.sh\" --window\n");
			MadeUpHome::Take(h.List(), at.string(), at.filename() == "kytylink.sh" && gone ? "PS5" : "KytyLink"); // (its player's own name for it)
			const auto list = Read(h.List());
			for (const char* version: {"0.1.0", "0.2.0"}) {
				auto install = Of(h, version);
				Run(install);
				CHECK(Says(install, "Added to Steam", InstallLine::Is::Done) && g_asked == 0 && Read(h.List()) == list);
				CHECK(fs::read_symlink(at) == h.places.App() / "kytylink.sh" && Read(at).find(version) != std::string::npos);
			}
			CHECK(fs::exists(h.Config() / "grid" / "2415919105_hero.png")); // it had no pictures
			Error error;
			CHECK(RemoveApp(h.places, false, error) && !fs::is_symlink(at) && fs::exists(at.parent_path()) == (at.parent_path() == h.places.own));
		}
	}
	// One that starts what is not ours: that is left as it is, and nothing is doubled.
	for (const char* other: {"bin/mine.sh", "bin/window.sh", "../elsewhere-kytylink.sh"}) {
		MadeUpHome h;
		const auto at = h.home / other;
		Write(at, "#!/bin/sh\nexec something else\n");
		MadeUpHome::Take(h.List(), at.string());
		auto install = Of(h, "0.1.0");
		Run(install);
		CHECK(!install.Failed() && Says(install, "Steam has another KytyLink", InstallLine::Is::Fault) && g_asked == 0 && h.InSteam() == 1);
		CHECK(!fs::is_symlink(at) && Read(at) == "#!/bin/sh\nexec something else\n" && h.Version() == "0.1.0");
		fs::remove(at);
	}
}

// Asked, and no answer: it says what to do, and asked again at once Steam would perhaps have two.
void SteamIsSilent() {
	MadeUpHome h;
	g_answers = false;
	{
		auto install = Of(h, "0.1.0");
		CHECK(Run(install) >= 19);
		CHECK(!install.Failed() && Says(install, "Steam was asked, and has not answered", InstallLine::Is::Fault) && install.Next().find("Add a Non-Steam Game") != std::string::npos);
	}
	CHECK(g_asked == 1 && fs::exists(h.places.asked));
	{
		auto install = Of(h, "0.1.0");
		Run(install);
		CHECK(g_asked == 1);
	}
	{ // it writes it down while it is waited for
		auto install = Of(h, "0.1.0");
		for (int i = 0; i < 5; i++) {
			install.Follow(SECOND_US * (i + 1));
		}
		CHECK(!install.IsOver());
		MadeUpHome::Take(h.List(), (h.places.App() / "kytylink.sh").string());
		install.Follow(9 * SECOND_US);
		install.Follow(11 * SECOND_US);
		install.Follow(13 * SECOND_US);
		CHECK(install.IsOver() && Says(install, "Added to Steam", InstallLine::Is::Done) && g_asked == 1 && h.InSteam() == 1 && !fs::exists(h.places.asked));
		CHECK(fs::exists(h.Config() / "grid" / "2415919105_hero.png"));
	}
	{ // no Steam at all
		MadeUpHome none;
		fs::remove_all(none.places.steam.folder);
		auto install = Of(none, "0.1.0");
		Run(install);
		CHECK(!install.Failed() && none.Version() == "0.1.0" && Says(install, "Steam was not found", InstallLine::Is::Fault));
	}
}

// Unpacked by hand anywhere: what lies there stays.
void FromAnotherFolder() {
	MadeUpHome    h;
	InstallPlaces places = h.places;
	places.package       = h.Package(h.home / "kytylink-0.1.0-frame", "0.1.0");
	Install install(places);
	Run(install);
	CHECK(!install.Failed() && h.Version() == "0.1.0" && fs::exists(places.package / "bin/kytylink") && !fs::exists(h.places.own / "app-new"));
	// And from its own place it only looks after its entries.
	fs::remove_all(h.places.menu);
	places.package = h.places.App();
	Install again(places);
	Run(again);
	CHECK(!again.Failed() && h.Version() == "0.1.0" && fs::exists(h.places.menu / "kytylink.desktop") && h.InSteam() == 1);
}

// No room, a limit on how large a file may get stands for it; and a place that is none.
void NotInstalled() {
	std::signal(SIGXFSZ, SIG_IGN);
	rlimit before {};
	getrlimit(RLIMIT_FSIZE, &before);
	MadeUpHome h;
	{
		auto first = Of(h, "0.1.0");
		Run(first);
	}
	InstallPlaces places = h.places;
	places.package       = h.Package(h.home / "unpacked", "0.2.0");
	Install      install(places);
	const rlimit none = {0, before.rlim_max};
	setrlimit(RLIMIT_FSIZE, &none);
	Run(install);
	setrlimit(RLIMIT_FSIZE, &before);
	CHECK(install.Failed() && Says(install, "Not installed", InstallLine::Is::Fault) && h.Version() == "0.1.0" && h.KeptAll() && !fs::exists(h.places.own / "app-new"));

	fs::rename(h.places.App(), h.home / "elsewhere");
	fs::create_symlink(h.home / "elsewhere", h.places.App());
	auto linked = Of(h, "0.3.0");
	Run(linked);
	CHECK(linked.Failed() && fs::is_symlink(h.places.App()) && Read(h.home / "elsewhere/lib/kytylink/one") == "0.1.0");
}

// It is killed at any moment of putting the newer one in its place: one of the two is there, whole.
void Killed() {
	int newer = 0;
	for (int us = 0; us < 1500; us += 50) {
		MadeUpHome h;
		{
			auto first = Of(h, "0.1.0");
			Run(first);
		}
		InstallPlaces places = h.places;
		places.package       = h.Package(h.places.own / "down.x1/kytylink-0.2.0-frame", "0.2.0");
		const pid_t child = fork();
		if (child == 0) {
			Error error;
			PutInPlace(places, error);
			_exit(0);
		}
		usleep(static_cast<useconds_t>(us));
		kill(child, SIGKILL);
		waitpid(child, nullptr, 0);
		const auto version = h.Version();
		CHECK(version == "0.1.0" || version == "0.2.0");
		CHECK(Read(h.places.App() / "bin/kytylink") == "program " + version && Read(h.places.App() / "kytylink.sh").find(version) != std::string::npos && h.KeptAll());
		newer += version == "0.2.0" ? 1 : 0;
	}
	std::printf("killed 30 times: %d newer, %d as before\n", newer, 30 - newer);
}

// The older one runs meanwhile: its files stay until the next time.
void WhileItRuns() {
	MadeUpHome h;
	{
		auto first = Of(h, "0.1.0");
		Run(first);
	}
	fs::remove(h.places.App() / "bin/kytylink");
	fs::copy_file("/proc/self/exe", h.places.App() / "bin/kytylink");
	const pid_t child = fork();
	if (child == 0) {
		execl((h.places.App() / "bin/kytylink").c_str(), "kytylink", "wait", nullptr);
		_exit(1);
	}
	usleep(300000);
	auto second = Of(h, "0.2.0");
	Run(second);
	CHECK(!second.Failed() && h.Version() == "0.2.0" && Read(h.places.own / "app-before/lib/kytylink/one") == "0.1.0");
	kill(child, SIGKILL);
	waitpid(child, nullptr, 0);
	auto third = Of(h, "0.3.0");
	Run(third);
	CHECK(h.Version() == "0.3.0" && !fs::exists(h.places.own / "app-before"));
}

void Removed() {
	for (const bool all: {false, true}) {
		MadeUpHome h;
		auto       install = Of(h, "0.1.0");
		Run(install);
		Write(h.places.menu / "other.desktop", "x");
		Error error;
		CHECK(RemoveApp(h.places, all, error) && !error.Any());
		CHECK(!fs::exists(h.places.App()) && !fs::exists(h.places.menu / "kytylink.desktop") && !fs::exists(h.places.menu / "kytylink-remove.desktop"));
		CHECK(fs::exists(h.places.menu / "other.desktop") && fs::exists(h.places.own) == !all && (all || h.KeptAll()) && h.InSteam() == 1);
		if (!all) { // and once more
			auto again = Of(h, "0.2.0");
			Run(again);
			CHECK(h.Version() == "0.2.0" && h.KeptAll() && h.InSteam() == 1 && g_asked == 1);
		}
	}
	MadeUpHome h; // the folder there is something else
	Write(h.places.App() / "mine", "x");
	Error error;
	CHECK(!RemoveApp(h.places, true, error) && error.Any() && fs::exists(h.places.App() / "mine") && h.KeptAll());
}

} // namespace

int main(int argc, char** argv) {
	if (argc == 2 && std::strcmp(argv[1], "wait") == 0) {
		sleep(20);
		return 0;
	}
	if (geteuid() == 0) {
		std::printf("not as root\n");
		return 1;
	}
	FreshThenTwiceThenNewer();
	OlderEntry();
	SteamIsSilent();
	FromAnotherFolder();
	NotInstalled();
	Killed();
	WhileItRuns();
	Removed();
	return Result();
}
