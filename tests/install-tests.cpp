// "kytylink --install" and "--remove" without their window: a made-up home with made-up packages, and a made-up Steam that runs, as on a Steam Frame.
#include "app/system/install.h"
#include "app/system/steamShortcuts.h"
#include "app/system/throughSteam.h"

#include "pads-check.h"

#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cstddef>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <string>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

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

constexpr const char* PICTURES = " Its pictures show after the headset restarts.";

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

Install Of(const MadeUpHome& h, const std::string& version, InstallAnswer before = InstallAnswer::Yes) {
	InstallPlaces places = h.places;
	places.version       = version;
	places.package       = h.Package(h.places.own / "down.x1" / ("kytylink-" + version + "-frame"), version);
	return Install(places, before);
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
		CHECK(!install.Failed() && install.Lines().size() == 2 && Says(install, "Installed", InstallLine::Is::Done) && Says(install, "In Steam", InstallLine::Is::Done));
		CHECK(install.Next() == "Start KytyLink from Steam."s + (turn == 0 ? PICTURES : "")); // only what is new has to wait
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
			const std::string script = "#!/bin/sh\nexec \"${0%/*}/kytylink.sh\" --window\n";
			const fs::path    kept   = at.string() + ".before-kytylink";
			fs::create_directories(at.parent_path());
			gone ? void() : Write(at, script);
			MadeUpHome::Take(h.List(), at.string(), at.filename() == "kytylink.sh" && gone ? "PS5" : "KytyLink"); // (its player's own name for it)
			const auto list = Read(h.List());
			for (const char* version: {"0.1.0", "0.2.0"}) {
				const std::string pictures = fs::exists(h.Config() / "grid") ? "" : PICTURES;
				auto install = Of(h, version);
				Run(install);
				CHECK(Says(install, "In Steam", InstallLine::Is::Done) && g_asked == 0 && Read(h.List()) == list);
				CHECK(fs::read_symlink(at) == h.places.App() / "kytylink.sh" && Read(at).find(version) != std::string::npos);
				CHECK(install.Next() == (at.parent_path() == h.places.own ? "Start KytyLink from Steam." : "Start it from Steam. Keep the folder ~/kytylink-0.1.0-frame.") + pictures);
				CHECK(gone ? !fs::exists(kept) : Read(kept) == script);
			}
			if (!gone) { // its player puts another one there: that is kept too, and the first one stays
				fs::remove(at);
				Write(at, script + "# mine");
				auto install = Of(h, "0.2.0");
				Run(install);
				CHECK(fs::is_symlink(at) && Read(kept) == script && Read(kept.string() + "-2") == script + "# mine");
			}
			CHECK(fs::exists(h.Config() / "grid" / "2415919105_hero.png")); // it had no pictures
			Error error;
			CHECK(RemoveApp(h.places, false, error) == Removal::Done && !fs::is_symlink(at) && fs::exists(at) == !gone && (gone || Read(at) == script + "# mine"));
		}
	}
	{ // Its folder was deleted: it is not made again, and nothing is doubled.
		MadeUpHome h;
		MadeUpHome::Take(h.List(), (h.home / "kytylink-0.1.0-frame/kytylink.sh").string());
		auto install = Of(h, "0.1.0");
		Run(install);
		CHECK(!install.Failed() && Says(install, "Old entry", InstallLine::Is::Fault) && g_asked == 0 && h.InSteam() == 1 && !fs::exists(h.home / "kytylink-0.1.0-frame"));
	}
	// One that starts what is not ours: that is left as it is, and nothing is doubled.
	for (const char* other: {"bin/mine.sh", "bin/window.sh", "elsewhere/kytylink.sh"}) {
		MadeUpHome        h;
		const bool        outside = other[0] == 'e';
		const auto        at      = h.home / other;
		const std::string script  = outside ? "#!/bin/sh\nexec kytylink\n" : "#!/bin/sh\nexec something else\n";
		Write(at, script);
		if (outside) { // (ours, but not below the home)
			setenv("HOME", (h.home / "home").c_str(), 1);
		}
		MadeUpHome::Take(h.List(), at.string());
		auto install = Of(h, "0.1.0");
		Run(install);
		CHECK(!install.Failed() && Says(install, "Old entry", InstallLine::Is::Fault) && g_asked == 0 && h.InSteam() == 1);
		CHECK(!fs::is_symlink(at) && Read(at) == script && h.Version() == "0.1.0" && !fs::exists(at.string() + ".before-kytylink"));
	}
}

// Asked, and no answer: it says what to do, and asked again at once Steam would perhaps have two.
void SteamIsSilent() {
	MadeUpHome h;
	g_answers = false;
	{
		auto install = Of(h, "0.1.0");
		CHECK(Run(install) >= 19);
		CHECK(!install.Failed() && Says(install, "No answer", InstallLine::Is::Fault) && install.Next().find("Add a Non-Steam Game") != std::string::npos);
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
		CHECK(install.IsOver() && Says(install, "In Steam", InstallLine::Is::Done) && g_asked == 1 && h.InSteam() == 1 && !fs::exists(h.places.asked));
		CHECK(fs::exists(h.Config() / "grid" / "2415919105_hero.png"));
	}
	{ // no Steam at all
		MadeUpHome none;
		fs::remove_all(none.places.steam.folder);
		auto install = Of(none, "0.1.0");
		Run(install);
		CHECK(!install.Failed() && none.Version() == "0.1.0" && Says(install, "No Steam", InstallLine::Is::Fault));
	}
}

// Unpacked by hand anywhere: what lies there stays.
void FromAnotherFolder() {
	MadeUpHome    h;
	InstallPlaces places = h.places;
	places.package       = h.Package(h.home / "kytylink-0.1.0-frame", "0.1.0");
	Install install(places, InstallAnswer::Yes);
	Run(install);
	CHECK(!install.Failed() && h.Version() == "0.1.0" && fs::exists(places.package / "bin/kytylink") && !fs::exists(h.places.own / "app-new"));
	// And from its own place it only looks after its entries.
	fs::remove_all(h.places.menu);
	places.package = h.places.App();
	Install again(places, InstallAnswer::Yes);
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
	Install      install(places, InstallAnswer::Yes);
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

// It is killed around the moment at which the newer one comes into its place: one of the two is there, whole. How long that takes is found on the way, so that both come about.
void Killed() {
	int newer = 0;
	int older = 0;
	int us    = 0;
	for (int i = 0; i < 400 && (i < 40 || newer < 5 || older < 5); i++) {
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
		version == "0.2.0" ? newer++ : older++;
		us = version == "0.2.0" ? us * 3 / 4 : us + 20 + us / 8;
	}
	std::printf("killed: %d newer, %d as before, at about %d us\n", newer, older, us);
	CHECK(newer >= 5 && older >= 5);
}

// The older one runs meanwhile: its files stay until the next time.
pid_t Runs(const fs::path& app) {
	fs::remove(app / "bin/kytylink");
	fs::copy_file("/proc/self/exe", app / "bin/kytylink");
	const pid_t child = fork();
	if (child == 0) {
		execl((app / "bin/kytylink").c_str(), "kytylink", "wait", nullptr);
		_exit(1);
	}
	usleep(300000);
	return child;
}

void WhileItRuns() {
	MadeUpHome h;
	{
		auto first = Of(h, "0.1.0");
		Run(first);
	}
	const pid_t child = Runs(h.places.App());
	auto second = Of(h, "0.2.0");
	Run(second);
	CHECK(!second.Failed() && h.Version() == "0.2.0" && Read(h.places.own / "app-before/lib/kytylink/one") == "0.1.0");
	kill(child, SIGKILL);
	waitpid(child, nullptr, 0);
	auto third = Of(h, "0.3.0");
	Run(third);
	CHECK(h.Version() == "0.3.0" && !fs::exists(h.places.own / "app-before"));

	// Two older ones at once: neither loses its files, and nothing is removed while one runs.
	std::vector<pid_t> run;
	for (const char* version: {"0.4.0", "0.5.0"}) {
		run.push_back(Runs(h.places.App()));
		auto next = Of(h, version);
		Run(next);
	}
	CHECK(h.Version() == "0.5.0" && Read(h.places.own / "app-before/lib/kytylink/one") == "0.3.0" && Read(h.places.own / "app-before-2/lib/kytylink/one") == "0.4.0");
	Error error;
	CHECK(RemoveApp(h.places, false, error) == Removal::Open && h.Version() == "0.5.0" && fs::exists(h.places.menu / "kytylink.desktop") && fs::exists(h.places.own / "app-before-2"));
	for (const pid_t one: run) {
		kill(one, SIGKILL);
		waitpid(one, nullptr, 0);
	}
	auto last = Of(h, "0.6.0");
	Run(last);
	CHECK(h.Version() == "0.6.0" && !fs::exists(h.places.own / "app-before") && !fs::exists(h.places.own / "app-before-2"));
}

// The same where the home is behind a link, as on systems that have it in /var: a program's own path has none in it.
void WhileItRunsBehindALink() {
	MadeUpHome h;
	const auto link = fs::path(h.home.native() + "-link");
	fs::create_directory_symlink(h.home, link);
	h.places.own = link / ".local/share/kytylink";
	{
		auto first = Of(h, "0.1.0");
		Run(first);
	}
	const pid_t child  = Runs(h.places.App());
	auto        second = Of(h, "0.2.0");
	Run(second);
	ClearOlders(h.places.own);
	Error error;
	CHECK(h.Version() == "0.2.0" && Read(h.places.own / "app-before/lib/kytylink/one") == "0.1.0" && RemoveApp(h.places, false, error) == Removal::Open);
	kill(child, SIGKILL);
	waitpid(child, nullptr, 0);
	ClearOlders(h.places.own);
	Error none;
	CHECK(!fs::exists(h.places.own / "app-before") && RemoveApp(h.places, false, none) == Removal::Done);
	fs::remove(link);
}

// All below it: names, contents, and when it was changed.
std::string AllOf(const fs::path& folder) {
	std::vector<std::string> all;
	for (const auto& at: fs::recursive_directory_iterator(folder)) {
		all.push_back(at.path().native() + " " + std::to_string(at.last_write_time().time_since_epoch().count()) + " " + (at.is_regular_file() ? Read(at.path()) : ""));
	}
	std::ranges::sort(all);
	std::string text;
	for (const auto& one: all) {
		text += one + "\n";
	}
	return text;
}

// An app that updates itself: the package and the menu, and nothing of Steam's, whether its entry is there, or there is none, or it is an older KytyLink's.
void OnlyTheFiles() {
	for (const int kind: {0, 1, 2}) {
		MadeUpHome h;
		if (kind == 0) {
			auto first = Of(h, "0.1.0");
			Run(first);
		} else if (kind == 2) {
			MadeUpHome::Take(h.List(), (h.home / "old/kytylink.sh").string());
			Write(h.home / "old/kytylink.sh", "old");
		}
		g_asked            = 0;
		const auto before  = AllOf(h.places.steam.folder);
		const auto run     = AllOf(h.home / "run");
		auto       places  = h.places;
		places.version     = "0.2.0";
		places.files_only  = true;
		places.package     = h.Package(h.places.own / "down.x1/kytylink-0.2.0-frame", "0.2.0");
		Install update(places, InstallAnswer::Yes);
		CHECK(Run(update) <= 2 && !update.Failed() && update.Lines().size() == 1 && Says(update, "Installed", InstallLine::Is::Done) && h.Version() == "0.2.0" && h.KeptAll());
		CHECK(g_asked == 0 && AllOf(h.places.steam.folder) == before && AllOf(h.home / "run") == run && (kind != 2 || Read(h.home / "old/kytylink.sh") == "old"));
		CHECK(fs::exists(h.places.menu / "kytylink.desktop") && fs::exists(h.places.menu / "kytylink-remove.desktop"));
	}
}

// A disk that cannot exchange two names: the system says so for this test.
void WithoutExchange() {
	MadeUpHome h;
	{
		auto first = Of(h, "0.1.0");
		Run(first);
	}
	fs::create_directories(h.places.own / "app.old"); // of one that was cut off
	InstallPlaces places = h.places;
	places.package       = h.Package(h.places.own / "down.x1/kytylink-0.2.0-frame", "0.2.0");
	const pid_t child    = fork();
	if (child == 0) {
		sock_filter     words[] = {{BPF_LD | BPF_W | BPF_ABS, 0, 0, offsetof(seccomp_data, nr)},
		                           {BPF_JMP | BPF_JEQ | BPF_K, 0, 1, SYS_renameat2},
		                           {BPF_RET | BPF_K, 0, 0, SECCOMP_RET_ERRNO | EINVAL},
		                           {BPF_RET | BPF_K, 0, 0, SECCOMP_RET_ALLOW}};
		const sock_fprog filter  = {4, words};
		Error            error;
		if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 || prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &filter) != 0) {
			_exit(2);
		}
		if (renameat2(AT_FDCWD, "/", AT_FDCWD, "/", RENAME_EXCHANGE) == 0 || errno != EINVAL) {
			_exit(3);
		}
		_exit(PutInPlace(places, error) ? 0 : 1);
	}
	int how = 0;
	waitpid(child, &how, 0);
	CHECK(WIFEXITED(how) && WEXITSTATUS(how) == 0);
	CHECK(h.Version() == "0.2.0" && h.KeptAll() && !fs::exists(h.places.own / "app.old") && !fs::exists(places.package));
}

// All that is below a folder: names, what is in them, and when they were changed.
std::string All(const fs::path& folder) {
	std::vector<std::string> all;
	for (const auto& at: fs::recursive_directory_iterator(folder)) {
		all.push_back(at.path().string() + " " + std::to_string(fs::last_write_time(at.path()).time_since_epoch().count()) + " " + (at.is_regular_file() ? Read(at.path()) : ""));
	}
	std::ranges::sort(all);
	std::string text;
	for (const auto& one: all) {
		text += one + "\n";
	}
	return text;
}

// Whoever starts it by hand is asked, once, and until then nothing is touched. What it says goes by what is there.
void Asked() {
	constexpr const char* GOES = "It goes into your home folder and into Steam.";
	struct Case {
		std::string there, question, yes, next;
	};
	for (const auto& [there, question, yes, next]: {Case {"", "Install KytyLink 0.2.0?", "Install", GOES}, Case {"0.1.0", "Update KytyLink?", "Update", "0.1.0 is installed, this is 0.2.0. "s + GOES},
	                                                Case {"0.2.0", "Install again?", "Install", "KytyLink 0.2.0 is installed. "s + GOES}, Case {"none", "Update KytyLink?", "Update", "An older one is installed, this is 0.2.0. "s + GOES},
	                                                Case {"0.3.0", "KytyLink 0.2.0", "Install older", "This file has the older 0.2.0."}}) {
		for (const bool says: {false, true}) {
			MadeUpHome h;
			if (!there.empty()) {
				auto first = Of(h, there == "none" ? "0.1.0" : there);
				Run(first);
			}
			if (there == "none") { // of the very first ones, which did not write it down
				fs::remove(h.places.App() / "version");
			}
			auto       install = Of(h, "0.2.0", InstallAnswer::None);
			const auto before  = All(h.home);
			const int  steam   = g_asked;
			for (int i = 0; i < 10; i++) {
				install.Follow(SECOND_US * (i + 1));
			}
			CHECK(install.Asks() && install.Question() == question && install.Yes() == yes && install.Next() == next && install.Lines().size() == (there == "0.3.0" ? 1u : 0u));
			CHECK(All(h.home) == before && g_asked == steam);
			install.Answer(says);
			CHECK(!install.Asks());
			Run(install);
			CHECK(install.Failed() == !says && h.KeptAll());
			if (says) {
				CHECK(h.Version() == "0.2.0" && Says(install, "Installed", InstallLine::Is::Done) && h.InSteam() == 1);
			} else { // nobody could be asked
				CHECK(All(h.home) == before && g_asked == steam && install.Next().find(there == "0.3.0" ? "remove KytyLink first" : "With --yes") != std::string::npos);
			}
		}
	}
	// Asked before, also about the older one: no question more.
	MadeUpHome h;
	{
		auto newer = Of(h, "0.3.0");
		Run(newer);
	}
	auto install = Of(h, "0.2.0", InstallAnswer::Older);
	Run(install);
	CHECK(!install.Failed() && h.Version() == "0.2.0");
}

// An older file does not take a newer version's place by itself.
void OlderOverNewer() {
	CHECK(CompareVersions("0.1.0", "0.1.0") == 0 && CompareVersions("0.9.0", "0.10.0") < 0 && CompareVersions("1.0", "0.9.9") > 0 && CompareVersions("0.1", "0.1.0") == 0 && CompareVersions("0.1.0", "") > 0);
	for (const bool older: {false, true}) {
		MadeUpHome h;
		{
			auto newer = Of(h, "0.10.0");
			Run(newer);
		}
		CHECK(InstalledVersion(h.places) == "0.10.0");
		auto install = Of(h, "0.9.0");
		for (int i = 0; i < 10; i++) {
			install.Follow(SECOND_US * (i + 1));
		}
		CHECK(install.Asks() && !install.IsOver() && h.Version() == "0.10.0" && Says(install, "0.10.0 installed", InstallLine::Is::Fault) && install.Next() == "This file has the older 0.9.0.");
		install.Answer(older);
		Run(install);
		CHECK(install.Failed() == !older && h.Version() == (older ? "0.9.0" : "0.10.0") && InstalledVersion(h.places) == h.Version() && h.KeptAll() && h.InSteam() == 1);
		CHECK(older ? Says(install, "Installed", InstallLine::Is::Done) : install.Next().find("remove KytyLink first") != std::string::npos);
	}
	MadeUpHome h; // nothing of use is written there
	{
		auto first = Of(h, "0.1.0");
		Run(first);
	}
	Write(h.places.App() / "version", "what\n");
	auto install = Of(h, "0.0.1");
	Run(install);
	CHECK(!install.Failed() && h.Version() == "0.0.1");
}

// The whole way of a Steam Frame: our question to Steam, and the entry as SteamOS 0.5.12 has written it on a real one.
void AsAFrameDoesIt() {
	const std::string path = std::getenv("PATH") != nullptr ? std::getenv("PATH") : "";
	for (const char* wait: {"0", "2"}) { // at once, and late
		MadeUpHome h;
		h.places.steam.ask    = AskSteam;
		h.places.steam.marker = h.home / "marker";
		Write(h.home / "bin/steam", R"sh(#!/bin/sh
here=${0%/bin/steam}
[ -e "$here/marker" ] || exit 1
rm "$here/marker"
echo asked >> "$here/asked"
sleep )sh" + std::string(wait) + R"sh(
entry=$(printf %s "${1#steam://addnonsteamgame/}" | sed 's/%2F/\//g')
exe=$(sed -n 's/^Exec=//p' "$entry")
list=$here/.local/share/Steam/userdata/10/config/shortcuts.vdf
printf '\000shortcuts\000\0000\000\002appid\000\001\000\000\220\001AppName\000KytyLink\000\001Exe\000"%s"\000\001StartDir\000%s/\000\001icon\000%s\000\001ShortcutPath\000%s\000\001LaunchOptions\000\000\010\010\010' \
	"$exe" "${exe%/*}" "$(sed -n 's/^Icon=//p' "$entry")" "$entry" > "$list.new"
mv "$list.new" "$list"
)sh");
		fs::permissions(h.home / "bin/steam", fs::perms::owner_all);
		setenv("PATH", ((h.home / "bin").string() + ":" + path).c_str(), 1);
		const auto run = [&](const char* version) {
			auto install = Of(h, version);
			for (int i = 0; i < 1500 && !install.IsOver(); i++) {
				install.Follow(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()));
				usleep(10000);
			}
			CHECK(install.IsOver() && !install.Failed() && Says(install, "In Steam", InstallLine::Is::Done) && install.Next() == "Start KytyLink from Steam."s + (version == "0.1.0"s ? PICTURES : ""));
			CHECK(h.InSteam() == 1 && Read(h.home / "asked") == "asked\n" && h.Version() == version);
		};
		run("0.1.0");
		const auto list    = Read(h.List());
		const auto starter = (h.places.App() / "kytylink.sh").string();
		CHECK(list.find("\1Exe\0\""s + starter + "\"\0\1StartDir\0"s + h.places.App().string() + "/\0"s) != std::string::npos && list.find("\1ShortcutPath\0"s + (h.places.own / "KytyLink.desktop").string()) != std::string::npos);
		CHECK(fs::exists(h.Config() / "grid/2415919105_hero.png"));
		run("0.2.0");
		// Steam may write another way to start it, and its player another name: it is ours all the same.
		for (const std::string& exe: {"\"" + (h.places.own / "KytyLink.desktop").string() + "\"", (h.places.App() / "bin/kytylink").string(), starter}) {
			std::string other = list;
			other.replace(other.find("\"" + starter + "\""), starter.size() + 2, exe);
			other.replace(other.find("\1AppName\0KytyLink"s), 17, "\1AppName\0PS5"s);
			Write(h.List(), other);
			auto install = Of(h, "0.2.0");
			Run(install);
			CHECK(Says(install, "In Steam", InstallLine::Is::Done) && Read(h.List()) == other && Read(h.home / "asked") == "asked\n");
		}
		setenv("PATH", path.c_str(), 1);
	}
}

uint64_t g_game  = 0;
int      g_look  = 0; // so often `started` was asked
bool     g_marks = false; // a second start could see that the first one waits
fs::path g_mark;
int      g_after = 0; // it says yes from this one on; below 0: never

// On a Steam Frame a plain start goes to Steam, and nothing else does; what each condition does alone.
void HandedOver() {
	constexpr uint32_t OF_A_REAL_ONE = 2399745370; // and what its Steam calls it in its own log
	CHECK(SteamGameOf(OF_A_REAL_ONE) == 10306827882910973952u);
	MadeUpHome h;
	{
		auto install = Of(h, "0.1.0");
		Run(install);
	}
	SteamHere good = h.places.steam;
	good.program   = h.places.App() / "kytylink.sh";
	good.desktop   = true;
	good.asked     = h.home / "through";
	g_mark         = good.asked;
	good.start     = [](uint64_t game, Error&) {
		g_asked++;
		g_game  = game;
		g_marks = fs::exists(g_mark);
		return true;
	};
	good.started = [](uint64_t game) { return game == g_game && g_after >= 0 && g_look++ >= g_after; };
	const auto start = [&](const SteamHere& here, bool plain = true) {
		g_asked = g_look = 0;
		g_game  = 0;
		return StartThroughSteam(here, plain, 400'000);
	};
	const auto is = [](const ThroughSteam& s, bool given, bool fails, const std::string& why, int asked) { return s.given == given && s.fails == fails && s.why.find(why) != std::string::npos && s.why.empty() == why.empty() && g_asked == asked; };

	g_after = 2;
	CHECK(is(start(good), true, false, "Steam has started it", 1) && g_game == SteamGameOf(2415919105u) && g_marks && !fs::exists(good.asked));
	g_after = -1; // it is asked, and nothing comes: the app opens here
	CHECK(is(start(good), false, true, "has started nothing", 1) && !fs::exists(good.asked));
	g_after        = 0;
	SteamHere other = good; // no Steam Frame
	other.start     = nullptr;
	CHECK(is(start(other), false, false, "", 0));
	CHECK(is(start(good, false), false, false, "by hand", 0));
	other         = good;
	other.from_it = true;
	CHECK(is(start(other), false, false, "Steam has started this app", 0));
	other      = good;
	other.runs = [] { return false; };
	CHECK(is(start(other), false, true, "Steam does not run", 0));
	other.folder.clear();
	CHECK(is(start(other), false, true, "Steam does not run", 0));
	other       = good;
	other.start = [](uint64_t, Error& error) {
		error.Set("it does not start");
		return false;
	};
	CHECK(is(start(other), false, true, "it does not start", 0) && !fs::exists(good.asked));
	// While one waits: a second one from the desktop leaves it to that, and what is not from there opens. After a while a mark that was left counts no more.
	Write(good.asked, "");
	CHECK(is(start(good), true, false, "another start", 0));
	other         = good;
	other.desktop = false;
	CHECK(is(start(other), false, true, "just now", 0));
	fs::last_write_time(good.asked, fs::file_time_type::clock::now() - std::chrono::seconds(20));
	CHECK(is(start(other), true, false, "Steam has started it", 1));
	const auto list = Read(h.List());
	Write(h.List(), "");
	CHECK(is(start(good), false, true, "not in its library", 0));
	MadeUpHome::Take(h.List(), "/old/kytylink.sh");
	CHECK(is(start(good), false, true, "from another place", 0));
	Write(h.List(), list);

	// Who has started this app, by the number in its environment: the desktop hands on its own, and that is not this app's.
	other         = good;
	other.desktop = false;
	CHECK(!HasStarted(other, "") && !HasStarted(other, "0") && HasStarted(other, "1") && !HasStarted(good, "") && !HasStarted(good, "0"));
	CHECK(!HasStarted(good, "1") && !HasStarted(good, std::to_string(SteamGameOf(2415919106u))) && HasStarted(good, std::to_string(SteamGameOf(2415919105u))) && HasStarted(good, "2415919105"));
	other         = good;
	other.from_it = true;
	CHECK(!HasStarted(other, "1"));

	// The headset's own way: "steam" is told, and starts the app as Steam does, with the number in its environment.
	other         = good;
	other.start   = StartBySteam;
	other.started = RunsBySteam;
	const std::string path = std::getenv("PATH") != nullptr ? std::getenv("PATH") : "";
	fs::remove(h.places.App() / "bin/kytylink");
	fs::copy_file("/proc/self/exe", h.places.App() / "bin/kytylink");
	for (const char* const says: {"SteamGameId=${1#steam://rungameid/}", "SteamGameId=2415919105", "SteamGameId=0 SteamOverlayGameId=${1#steam://rungameid/}"}) {
		fs::remove(h.home / "told");
		Write(h.home / "bin/steam", "#!/bin/sh\nhere=${0%/bin/steam}\necho \"$*\" >> \"$here/told\"\n"s + says + " \"$here/.local/share/kytylink/app/bin/kytylink\" wait &\necho $! > \"$here/pid\"\n");
		fs::permissions(h.home / "bin/steam", fs::perms::owner_all);
		setenv("PATH", ((h.home / "bin").string() + ":" + path).c_str(), 1);
		CHECK(!RunsBySteam(SteamGameOf(2415919105u)));
		const auto real = StartThroughSteam(other, true, 5'000'000);
		CHECK(real.given && Read(h.home / "told") == "steam://rungameid/" + std::to_string(SteamGameOf(2415919105u)) + "\n");
		CHECK(RunsBySteam(SteamGameOf(2415919105u)) && !RunsBySteam(SteamGameOf(2415919106u)));
		if (const int pid = std::atoi(Read(h.home / "pid").c_str()); pid > 1) {
			kill(pid, SIGKILL);
		}
		usleep(100000);
	}
	setenv("PATH", path.c_str(), 1);
}

void Removed() {
	for (const bool all: {false, true}) {
		MadeUpHome h;
		auto       install = Of(h, "0.1.0");
		Run(install);
		Write(h.places.menu / "other.desktop", "x");
		for (const char* left: {"down.x9/a", "app-new/a", "app-before/a", "app.old/a"}) { // of those that were stopped
			Write(h.places.own / left, "x");
		}
		Error error;
		{ // while the install file is at work
			const int lock = open((h.places.own / "install.lock").c_str(), O_RDWR | O_CREAT, 0600);
			CHECK(flock(lock, LOCK_EX) == 0 && RemoveApp(h.places, all, error) == Removal::Installing && h.Version() == "0.1.0");
			close(lock);
			error.Clear();
		}
		CHECK(RemoveApp(h.places, all, error) == Removal::Done && !error.Any());
		CHECK(all || std::distance(fs::directory_iterator(h.places.own), {}) == 2); // the key and the settings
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
	CHECK(RemoveApp(h.places, true, error) == Removal::Failed && error.Any() && fs::exists(h.places.App() / "mine") && h.KeptAll());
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
	WhileItRunsBehindALink();
	OnlyTheFiles();
	WithoutExchange();
	OlderOverNewer();
	Asked();
	AsAFrameDoesIt();
	HandedOver();
	Removed();
	return Result();
}
