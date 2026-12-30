// This app in the player's Steam library: a made-up Steam in a folder of the test's own, never the one of this machine.
// "steam_tests where" says what Steam would start: the test puts copies of itself into places like those of the packages.
#include "app/system/steamAccount.h"
#include "app/system/steamLibrary.h"
#include "app/system/steamShortcuts.h"

#include "pads-check.h"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#include <unistd.h>
#endif

using namespace KytyLink;
using namespace std::string_literals;
namespace fs = std::filesystem;

namespace {

constexpr uint64_t SECOND_US = 1000000;

#ifdef _WIN32
const std::string PROGRAM = "C:\\a b\\kytylink.exe";
const std::string FOLDER  = "C:\\a b\\";
#else
const std::string PROGRAM = "/opt/a b/kytylink";
const std::string FOLDER  = "/opt/a b/";
#endif

std::string Read(const fs::path& file) {
	std::ifstream in(file, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), {}};
}

void Write(const fs::path& file, const std::string& bytes) {
	fs::create_directories(file.parent_path());
	std::ofstream(file, std::ios::binary) << bytes;
}

// All that lies in a folder, or the one file.
std::map<std::string, std::string> All(const fs::path& folder) {
	std::map<std::string, std::string> all;
	if (!fs::is_directory(folder)) {
		return {{folder.generic_string(), Read(folder)}};
	}
	for (const auto& at: fs::recursive_directory_iterator(folder)) {
		all[at.path().generic_string()] = at.is_regular_file() ? Read(at.path()) : "";
	}
	return all;
}

std::string Word(const std::string& name, const std::string& value) {
	return "\x01" + name + '\0' + value + '\0';
}
std::string Four(const std::string& name, const std::string& bytes) {
	return "\x02" + name + '\0' + bytes;
}
std::string Entry(int at, const std::string& inside) {
	return '\0' + std::to_string(at) + '\0' + inside + '\x08';
}
std::string List(const std::string& entries) {
	return "\0shortcuts\0"s + entries + "\x08\x08";
}

// Other programs' entries, written in the ways that are found, with values that nobody here knows.
const std::string FIRST = Entry(0, Four("appid", "\x11\x22\x33\x84"s) + Word("appname", "Another") + Word("exe", "\"/x/y z\" --now") + Word("StartDir", "/x/") + Word("sortas", "") +
                                       "\x07long\0\x08\x08\x08\x08\x08\x08\x08\x08"s + "\0tags\0"s + Word("0", "favorite") + "\x08");
const std::string FIFTH = Entry(5, Word("AppName", "KytyLink 2") + Word("Exe", PROGRAM + "2") + "\0tags\0\x08"s);

SteamShortcut Ours() {
	return {.name = "KytyLink", .program = PROGRAM, .starts_in = FOLDER, .icon = "/i.png", .options = "--x"};
}

std::string OursIn(int at, const std::string& number, const std::string& vr = "\0\0\0\0"s) {
	const std::string no  = "\0\0\0\0"s;
	const std::string yes = "\1\0\0\0"s;
	return Entry(at, Four("appid", number) + Word("AppName", "KytyLink") + Word("Exe", '"' + PROGRAM + '"') + Word("StartDir", '"' + FOLDER + '"') + Word("icon", "/i.png") + Word("ShortcutPath", "") +
	                     Word("LaunchOptions", "--x") + Four("IsHidden", no) + Four("AllowDesktopConfig", yes) + Four("AllowOverlay", yes) + Four("OpenVR", vr) + Four("Devkit", no) +
	                     Word("DevkitGameID", "") + Four("DevkitOverrideAppID", no) + Four("LastPlayTime", no) + Word("FlatpakAppID", "") + "\0tags\0\x08"s);
}

std::string Bytes4(uint32_t n) {
	return {static_cast<char>(n), static_cast<char>(n >> 8), static_cast<char>(n >> 16), static_cast<char>(n >> 24)};
}

void TheList() {
	SteamShortcuts list;
	uint32_t       number = 0;
	// Nothing, no entries, others: the new one comes to the end, and before and after it all is as it was.
	for (const auto& [others, at]: {std::pair {""s, 0}, {FIRST, 1}, {FIRST + FIFTH, 6}, {FIFTH + FIRST, 6}}) {
		for (const bool no_bytes: {false, true}) {
			CHECK(list.Read(others.empty() && no_bytes ? "" : List(others)) && list.Bytes() == List(others));
			CHECK(list.Look("KytyLink", PROGRAM, number) == SteamShortcuts::Has::Nothing && number == 0);
			number = list.Put(Ours());
			CHECK(number >= 0x80000000u);
#ifndef _WIN32
			CHECK(number == 0xC35029E5u); // as zlib reckons it, and as Steam does from the program in its quotes and the name
#endif
			CHECK(list.Bytes() == List(others + OursIn(at, Bytes4(number), "\0\0\0\0"s)));
			uint32_t found = 0;
			CHECK(list.Look("KytyLink", PROGRAM, found) == SteamShortcuts::Has::Program && found == number);
			CHECK(SteamShortcuts().Read(list.Bytes()));
		}
	}
	// Its number is another's: the next one.
	CHECK(list.Read(List(Entry(0, Four("appid", Bytes4(number)) + Word("AppName", "b")))) && list.Put(Ours()) == number + 1);

	// It has moved: the program, its folder and its picture change, and nothing else.
	const auto moved = [&](const std::string& path, const std::string& folder, const std::string& icon) {
		return List(FIRST + Entry(1, Four("AppID", "\5\0\0\x90"s) + Word("appname", "kytylink") + Word("exe", path) + Word("LaunchOptions", "--window") + Word("startdir", folder) + Word("Icon", icon) +
		                                 "\0tags\0"s + Word("0", "mine") + "\x08") + FIFTH);
	};
	CHECK(list.Read(moved("\"/old/kytylink\"", "", "a long picture's name")) && list.Look("KytyLink", PROGRAM, number) == SteamShortcuts::Has::Name && number == 0x90000005u);
	CHECK(list.Put(Ours()) == 0x90000005u && list.Bytes() == moved('"' + PROGRAM + '"', '"' + FOLDER + '"', "/i.png"));
	// One that lacks them gets them.
	CHECK(list.Read(List(FIRST + Entry(1, Word("AppName", "KytyLink")) + FIFTH)));
	number = list.Put(Ours());
	CHECK(number >= 0x80000000u && list.Bytes().starts_with("\0shortcuts\0"s + FIRST) && list.Bytes().ends_with(FIFTH + "\x08\x08"));
	uint32_t found = 0;
	CHECK(SteamShortcuts().Read(list.Bytes()) && list.Look("", PROGRAM, found) == SteamShortcuts::Has::Program && found == number);
	// The player's own name for it, and it has moved: it is not doubled.
	CHECK(list.Read(List(FIRST + Entry(1, Four("appid", "\5\0\0\x90"s) + Word("AppName", "PS5") + Word("Exe", "\"/old/kytylink.sh\"")) + FIFTH)) && list.Put(Ours()) == 0x90000005u);
	CHECK(list.Look("KytyLink", PROGRAM, number) == SteamShortcuts::Has::Program && number == 0x90000005u && list.Bytes().find("PS5") != std::string::npos && list.Bytes().find(Word("AppName", "KytyLink")) == std::string::npos);
	// Made of our menu's entry, or something in our folder.
	std::string starts;
	CHECK(list.Read(List(Entry(0, Word("AppName", "PS5") + Word("Exe", "\"/old/x.sh\"") + Word("ShortcutPath", "/own/KytyLink.desktop")))) && list.Look("KytyLink", PROGRAM, number, &starts) == SteamShortcuts::Has::Name && starts == "/old/x.sh");
	CHECK(list.Read(List(Entry(0, Word("AppName", "PS5") + Word("Exe", "/own/app/x")))) && list.Look("KytyLink", PROGRAM, number, nullptr, "/own") == SteamShortcuts::Has::Name);
	CHECK(list.Look("KytyLink", PROGRAM, number, nullptr, "/ow") == SteamShortcuts::Has::Nothing && list.Look("KytyLink", PROGRAM, number) == SteamShortcuts::Has::Nothing);
	// The player's own name for it, and options behind the program.
	CHECK(list.Read(List(Entry(0, Word("AppName", "PS5") + Word("exe", '"' + PROGRAM + "\" --window")))) && list.Look("KytyLink", PROGRAM, number) == SteamShortcuts::Has::Program);
	CHECK(list.Read(List(Entry(0, Word("AppName", "PS5") + Word("exe", PROGRAM)))) && list.Look("KytyLink", PROGRAM, number) == SteamShortcuts::Has::Program);
#ifdef _WIN32
	CHECK(list.Read(List(Entry(0, Word("exe", "\"c:/A B/KytyLink.exe\"")))) && list.Look("KytyLink", PROGRAM, number) == SteamShortcuts::Has::Program);
#endif
}

void BrokenLists() {
	const std::string whole = List(FIRST + OursIn(1, "\1\1\1\x81") + FIFTH);
	SteamShortcuts    list;
	CHECK(list.Read(whole));
	for (size_t size = 1; size < whole.size(); size++) { // the end is missing
		CHECK(!list.Read(whole.substr(0, size)));
	}
	CHECK(!list.Read(whole + '\0') && !list.Read(whole + '\x08') && !list.Read("no such file") && !list.Read(std::string(3, '\0')));
	size_t read = 0;
	for (size_t at = 0; at < whole.size(); at++) { // any byte is another: refused, or read and then well formed after a change too
		for (const char other: {'\0', '\1', '\2', '\7', '\x08', '\x0a', '9', '\xff'}) {
			std::string bytes = whole;
			bytes[at]         = other;
			if (list.Read(bytes)) {
				read++;
				list.Put(Ours());
				CHECK(SteamShortcuts().Read(list.Bytes()));
			}
		}
	}
	CHECK(read > 1000);
	std::string deep = "\0shortcuts\0"s;
	for (int i = 0; i < 2'000'000; i++) {
		deep += "\0" "0\0"s;
	}
	CHECK(!list.Read(deep));
}

void Accounts() {
	const auto user = [](const char* id, const std::string& more) { return "\t\""s + id + "\"\n\t{\n\t\t\"AccountName\"\t\t\"a \\\"b\\\" { }\"\n" + more + "\t}\n"; };
	const auto users = [](const std::string& all) { return "\"users\"\n{\n" + all + "}\n"; };
	// 76561197960265728 is the first of all: the folder is what is above it.
	const auto one = user("76561197960265738", "\t\t\"Timestamp\"\t\t\"100\"\n");
	const auto two = user("76561197960265748", "\t\t\"timestamp\"\t\t\"200\"\n");
	const auto was = user("76561197960265758", "\t\t\"MostRecent\"\t\t\"1\"\n\t\t\"Timestamp\"\t\t\"50\"\n");
	const auto not_now = user("76561197960265768", "\t\t\"mostrecent\"\t\t\"0\"\n\t\t\"Timestamp\"\t\t\"150\"\n");
	CHECK(SteamAccountOf(users(one)) == "10" && SteamAccountOf(users(one + two)) == "20" && SteamAccountOf(users(two + one)) == "20");
	CHECK(SteamAccountOf(users(was + two)) == "30" && SteamAccountOf(users(two + was + one)) == "30" && SteamAccountOf(users(not_now + two)) == "20");
	for (const char* bad: {"", "users", "\"users\"", "\"users\" {", "}}}}{{{{", "\"users\" { \"x\" { } }", "\"users\" { \"99999999999999999999999\" { \"Timestamp\" \"1\" } }"}) {
		CHECK(SteamAccountOf(bad).empty());
	}
	const std::string whole = users(one + two);
	for (size_t size = 0; size < whole.size(); size++) {
		SteamAccountOf(whole.substr(0, size));
	}
}

// ---- With files

bool g_runs         = false;   // Steam does
int  g_starts_after = 1 << 30; // or was started after so many looks
bool Runs() {
	return g_starts_after-- <= 0 || g_runs;
}

struct MadeUpSteam {
	MadeUpSteam() {
		folder = fs::temp_directory_path() / ("kytylink steam " + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		fs::create_directories(folder / "userdata" / "10" / "config");
		fs::create_directories(folder / "userdata" / "20" / "config");
		SignedIn("\"76561197960265738\" { \"Timestamp\" \"5\" } \"76561197960265748\" { \"Timestamp\" \"4\" }");
		here.folder    = folder;
		here.program   = fs::path(PROGRAM);
		here.runs      = Runs;
		g_runs         = false;
		g_starts_after = 1 << 30;
	}
	~MadeUpSteam() {
		std::error_code ignored;
		fs::remove_all(folder, ignored);
	}
	void SignedIn(const std::string& who) const { Write(folder / "config" / "loginusers.vdf", "\"users\" { " + who + " }"); }
	[[nodiscard]] fs::path Config(const char* account = "10") const { return folder / "userdata" / account / "config"; }
	[[nodiscard]] fs::path File() const { return Config() / "shortcuts.vdf"; }
	[[nodiscard]] uint32_t Number() const {
		SteamShortcuts list;
		uint32_t       number = 0;
		CHECK(list.Read(Read(File())) && list.Look("KytyLink", PROGRAM, number) == SteamShortcuts::Has::Program);
		return number;
	}
	[[nodiscard]] std::unique_ptr<SteamLibrary> Library() const { return MakeSteamLibrary(here); }

	fs::path  folder;
	SteamHere here;
};

bool Is(SteamLibrary& library, SteamEntry entry, SteamStep step = SteamStep::None) {
	return library.Entry() == entry && library.Step() == step;
}

void Whole() {
	for (const std::string& before: {"none"s, ""s, List(""), List(FIRST + FIFTH)}) {
		MadeUpSteam steam;
		if (before != "none") {
			Write(steam.File(), before);
		}
		const auto was     = All(steam.folder);
		auto       library = steam.Library();
		library->Follow(SECOND_US);
		library->Follow(9 * SECOND_US);
		CHECK(Is(*library, SteamEntry::Missing) && library->TakeNews() == "this app is not in its library" && library->TakeNews().empty());
		CHECK(All(steam.folder) == was); // not without the press
		library->Add();
		CHECK(Is(*library, SteamEntry::There) && library->TakeNews() == "this app was put into its library");
		const uint32_t    number = steam.Number();
		const std::string bytes  = Read(steam.File());
		const std::string others = before == "none" || before.empty() ? "" : before.substr(11, before.size() - 13);
		CHECK(bytes.starts_with("\0shortcuts\0"s + others) && bytes.ends_with("\x08\x08"));
		CHECK(Read(steam.Config() / "shortcuts-before-kytylink.vdf") == (before == "none" ? "" : before.empty() ? List("") : before));
		// The pictures, under the names that Steam gives them, and nothing left beside them.
		const auto        grid = steam.Config() / "grid";
		const std::string name = std::to_string(number);
		const fs::path    art  = fs::path(REPOSITORY) / "packages" / "steam-art";
		CHECK(Read(grid / (name + "p.png")) == Read(art / "library.png") && Read(grid / (name + ".png")) == Read(art / "header.png"));
		CHECK(Read(grid / (name + "_hero.png")) == Read(art / "hero.png") && Read(grid / (name + "_logo.png")) == Read(art / "logo.png"));
#ifdef _WIN32
		CHECK(All(grid).size() == 4 && bytes.find("\1icon\0"s + PROGRAM + '\0') != std::string::npos);
#else
		CHECK(All(grid).size() == 5 && bytes.find("\1icon\0"s + (grid / (name + "_icon.png")).string() + '\0') != std::string::npos);
		CHECK(Read(grid / (name + "_icon.png")) == Read(fs::path(REPOSITORY) / "app" / "icon" / "kytylink-256.png"));
#endif
		CHECK(All(steam.Config()).size() == (before == "none" ? 2 : 3) + All(grid).size());
		CHECK(All(steam.Config("20")).empty()); // the other account's
		// Once more, here and at the next start.
		const auto now = All(steam.folder);
		library->Add();
		library = steam.Library();
		CHECK(Is(*library, SteamEntry::There) && library->TakeNews() == "this app is in its library");
		library->Add();
		CHECK(All(steam.folder) == now);
	}
	// It was added in another way since the start: no second one.
	MadeUpSteam steam;
	auto        library = steam.Library();
	auto        other   = steam.Library();
	other->Add();
	const auto now = All(steam.folder);
	library->Add();
	CHECK(Is(*library, SteamEntry::There) && All(steam.folder) == now);
}

void Moved() {
	MadeUpSteam steam;
	auto        library = steam.Library();
	library->Add();
	const uint32_t number = steam.Number();
	const auto     grid   = steam.Config() / "grid";
	Write(grid / (std::to_string(number) + "p.png"), "the player's own");
	fs::remove(grid / (std::to_string(number) + "_logo.png"));
	std::string bytes = Read(steam.File());
	steam.here.program = steam.here.program.parent_path() / "newer" / steam.here.program.filename();
	library            = steam.Library();
	CHECK(Is(*library, SteamEntry::Moved) && library->TakeNews() == "this app is in its library, from another place" && Read(steam.File()) == bytes);
	library->Add();
	CHECK(Is(*library, SteamEntry::There));
	SteamShortcuts list;
	uint32_t       found = 0;
	const auto     now   = steam.here.program.u8string();
	CHECK(list.Read(Read(steam.File())) && list.Look("", std::string(now.begin(), now.end()), found) == SteamShortcuts::Has::Program && found == number);
	CHECK(list.Look("", PROGRAM, found) == SteamShortcuts::Has::Nothing); // not beside the old one
	CHECK(Read(grid / (std::to_string(number) + "p.png")) == "the player's own" && !Read(grid / (std::to_string(number) + "_logo.png")).empty());
}

void WhileItRuns() {
	MadeUpSteam steam;
	const auto  was = All(steam.folder);
	g_runs          = true;
	auto library    = steam.Library();
	library->TakeNews();
	library->Add();
	CHECK(Is(*library, SteamEntry::Missing, SteamStep::CloseFirst) && library->TakeNews() == "it runs, and this waits for its end");
	for (uint64_t second = 1; second < 100; second++) {
		library->Follow(second * SECOND_US);
	}
	library->Add(); // again and again
	CHECK(Is(*library, SteamEntry::Missing, SteamStep::CloseFirst) && library->TakeNews().empty() && All(steam.folder) == was);
	// At its end it writes its list anew, and then ours comes.
	Write(steam.File(), List(FIRST));
	g_runs = false;
	library->Follow(99 * SECOND_US + 1); // (it does not look all the time)
	CHECK(Is(*library, SteamEntry::Missing, SteamStep::CloseFirst));
	library->Follow(101 * SECOND_US);
	CHECK(Is(*library, SteamEntry::There) && steam.Number() != 0 && Read(steam.File()).find(FIRST) != std::string::npos);

	// It is started just before the list is written: that stays as it is. Or just after: perhaps it has not read it, so that is looked at again.
	for (const int looks: {1, 2}) {
		MadeUpSteam other;
		Write(other.File(), List(FIRST));
		library        = other.Library();
		g_starts_after = looks;
		library->Add();
		CHECK(library->Step() == SteamStep::CloseFirst && (Read(other.File()) == List(FIRST)) == (looks == 1));
		Write(other.File(), List(FIRST)); // what it knows
		g_starts_after = 1 << 30;
		library->Follow(500 * SECOND_US);
		CHECK(Is(*library, SteamEntry::There) && other.Number() != 0);
	}
}

void WhichAccount() {
	MadeUpSteam steam;
	steam.SignedIn("\"76561197960265738\" { \"Timestamp\" \"5\" } \"76561197960265748\" { \"Timestamp\" \"6\" }");
	steam.Library()->Add();
	CHECK(fs::exists(steam.Config("20") / "shortcuts.vdf") && !fs::exists(steam.File()));
	// Without that file: whose folder changed last.
	fs::remove(steam.folder / "config" / "loginusers.vdf");
	CHECK(Is(*steam.Library(), SteamEntry::NoSteam)); // nobody has ever played here
	Write(steam.Config("20") / "localconfig.vdf", "x");
	Write(steam.Config("10") / "localconfig.vdf", "x");
	Write(steam.folder / "userdata" / "0" / "config" / "localconfig.vdf", "x");
	Write(steam.folder / "userdata" / "ac" / "config" / "localconfig.vdf", "x");
	fs::last_write_time(steam.Config("20") / "localconfig.vdf", fs::file_time_type::clock::now() - std::chrono::hours(1));
	steam.Library()->Add();
	CHECK(fs::exists(steam.File()));
	// The one that signed in last has no folder yet: no other one is taken for it.
	steam.SignedIn("\"76561197960265738\" { \"Timestamp\" \"5\" } \"76561197960265758\" { \"Timestamp\" \"6\" }");
	CHECK(Is(*steam.Library(), SteamEntry::NoSteam));
}

void NothingToWriteTo() {
	{ // no Steam; and a place of ours that is gone the next time
		MadeUpSteam steam;
		steam.here.program = "";
		CHECK(Is(*steam.Library(), SteamEntry::NoSteam));
		steam.here.folder = "";
		auto library      = steam.Library();
		library->Add();
		CHECK(Is(*library, SteamEntry::NoSteam) && library->TakeNews() == "there is none of this user's");
		steam.here.folder = steam.folder / "nowhere";
		CHECK(Is(*steam.Library(), SteamEntry::NoSteam));
		steam.here.from_it = true; // Steam has started it
		CHECK(Is(*steam.Library(), SteamEntry::There));
	}
	for (const bool large: {false, true}) { // a broken list, one that is too large
		MadeUpSteam steam;
		const auto  bytes = List(FIRST).substr(0, 40);
		Write(steam.File(), bytes);
		if (large) {
			Write(steam.File(), List(FIRST));
			fs::resize_file(steam.File(), 33u << 20);
		}
		const auto size    = fs::file_size(steam.File());
		auto       library = steam.Library();
		CHECK(Is(*library, SteamEntry::Missing));
		library->TakeNews();
		library->Add();
		CHECK(Is(*library, SteamEntry::Missing, SteamStep::Failed) && library->TakeNews().ends_with(large ? "too large" : "is broken"));
		CHECK(All(steam.Config()).size() == 1 && fs::file_size(steam.File()) == size && (large || Read(steam.File()) == bytes));
		// The player has mended it and presses again.
		Write(steam.File(), List(FIRST));
		library->Add();
		CHECK(Is(*library, SteamEntry::There));
	}
	{ // some thousand entries
		MadeUpSteam steam;
		std::string many;
		for (int i = 0; i < 20000; i++) {
			many += Entry(i, Word("AppName", "Another " + std::to_string(i)) + Word("Exe", std::string(200, 'x')) + "\0tags\0\x08"s);
		}
		Write(steam.File(), List(many));
		auto library = steam.Library();
		library->Add();
		CHECK(Is(*library, SteamEntry::There) && Read(steam.File()).starts_with("\0shortcuts\0"s + many + "\0" "20000\0"s));
	}
	{ // the folder for the pictures is none
		MadeUpSteam steam;
		Write(steam.Config() / "grid", "");
		Write(steam.File(), List(FIRST));
		const auto was     = All(steam.folder);
		auto       library = steam.Library();
		library->Add();
		CHECK(Is(*library, SteamEntry::Missing, SteamStep::Failed) && All(steam.folder) == was);
	}
}

#ifdef _WIN32
// Somebody holds the list: it cannot be put in its place, and what was made for it goes again.
void NotWritten() {
	MadeUpSteam steam;
	Write(steam.File(), List(FIRST));
	const HANDLE held    = CreateFileW(steam.File().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	auto         library = steam.Library();
	library->Add();
	CHECK(Is(*library, SteamEntry::Missing, SteamStep::Failed) && Read(steam.File()) == List(FIRST) && !fs::exists(steam.Config() / "grid"));
	CloseHandle(held);
	library->Add();
	CHECK(Is(*library, SteamEntry::There));
}
#else
// No room: a limit on how large a file may get stands for the full disk.
void NotWritten() {
	std::signal(SIGXFSZ, SIG_IGN);
	rlimit before {};
	getrlimit(RLIMIT_FSIZE, &before);
	const std::string large = List(Entry(0, Word("AppName", std::string(3 << 20, 'x'))));
	for (const rlim_t room: {rlim_t {0}, rlim_t {30000}, rlim_t {3 << 20}}) { // for nothing, for some of the pictures, for all but the list
		MadeUpSteam steam;
		Write(steam.File(), large);
		const auto   was   = All(steam.folder);
		const rlimit small = {room, before.rlim_max};
		auto         library = steam.Library();
		setrlimit(RLIMIT_FSIZE, &small);
		library->Add();
		setrlimit(RLIMIT_FSIZE, &before);
		CHECK(Is(*library, SteamEntry::Missing, SteamStep::Failed) && All(steam.folder) == was);
		library->Add();
		CHECK(Is(*library, SteamEntry::There));
	}
}

// What is a link leads to where nobody wants to be written to.
void Links() {
	for (const char* which: {"userdata", "userdata/10", "userdata/10/config", "userdata/10/config/shortcuts.vdf", "userdata/10/config/grid"}) {
		MadeUpSteam steam;
		Write(steam.File(), List(FIRST));
		fs::create_directories(steam.Config() / "grid");
		fs::rename(steam.folder / which, steam.folder / "elsewhere");
		fs::create_symlink(steam.folder / "elsewhere", steam.folder / which);
		const auto was     = All(steam.folder / "elsewhere");
		auto       library = steam.Library();
		library->Add();
		CHECK(library->Entry() != SteamEntry::There && All(steam.folder / "elsewhere") == was && fs::is_symlink(steam.folder / which));
	}
}

std::string Says(const fs::path& program, const std::string& before) {
	std::string said;
	FILE*       out = popen((before + " '" + program.string() + "' where").c_str(), "r");
	for (int c = out != nullptr ? std::fgetc(out) : EOF; c != EOF; c = std::fgetc(out)) {
		said += static_cast<char>(c);
	}
	if (out != nullptr) {
		pclose(out);
	}
	return said;
}

void WhatSteamStarts() {
	MadeUpSteam    steam;
	std::error_code error;
	const auto     self   = fs::read_symlink("/proc/self/exe", error);
	const auto     folder = fs::canonical(steam.folder);
	const auto     copy   = [&](const char* to) {
		fs::create_directories((folder / to).parent_path());
		fs::copy_file(self, folder / to);
		return folder / to;
	};
	const auto plain = copy("plain/usr/bin/kytylink");
	const auto frame = copy("frame/bin/kytylink");
	const auto apart = copy("appimage_extracted_0a/usr/bin/kytylink");
	Write(folder / "frame" / "kytylink.sh", "");
	const std::string image = " APPIMAGE=/home/me/KytyLink.AppImage ";
	CHECK(Says(plain, "env -u APPIMAGE -u APPDIR") == plain.string() + "|");
	CHECK(Says(frame, "env -u APPIMAGE -u APPDIR") == (folder / "frame" / "kytylink.sh").string() + "|");
	CHECK(Says(plain, image + "APPDIR='" + (folder / "plain").string() + "'") == "/home/me/KytyLink.AppImage|");
	CHECK(Says(plain, image + "APPDIR=/tmp/.mount_other") == plain.string() + "|"); // another one has started us
	CHECK(Says(apart, image) == "/home/me/KytyLink.AppImage|--appimage-extract-and-run");
	CHECK(Says(apart, "env -u APPIMAGE -u APPDIR") == "|");

	// Where Steam is found, below a home that is made up as well.
	const std::string home = std::getenv("HOME") != nullptr ? std::getenv("HOME") : "";
	setenv("HOME", folder.c_str(), 1);
	unsetenv("SteamGameId");
	CHECK(FindSteam({}).folder.empty());
	fs::create_directories(folder / ".local/share/Steam/userdata");
	CHECK(geteuid() == 0 || (FindSteam({}).folder == folder / ".local/share/Steam" && !FindSteam({}).from_it && FindSteam({}).ask == nullptr));
	fs::create_directories(folder / "debian/userdata");
	fs::create_directories(folder / ".steam");
	fs::create_symlink(folder / "debian", folder / ".steam/steam");
	setenv("SteamGameId", "9223372036854775808", 1);
	CHECK(geteuid() == 0 || (FindSteam({}).folder == folder / "debian" && FindSteam({}).from_it));
	CHECK(FindSteam(steam.folder).folder == steam.folder && !FindSteam(steam.folder).from_it && !FindSteam(steam.folder).runs());
	unsetenv("SteamGameId");
	if (geteuid() != 0) { // whether it runs: a copy of this program with its name, for a second
		const auto runs   = FindSteam({}).runs;
		const bool before = runs(); // (perhaps the one of whoever sits here)
		CHECK(std::system(("'" + copy("bin/steam").string() + "' wait &").c_str()) == 0);
		usleep(300000);
		CHECK(runs());
		usleep(1200000);
		CHECK(runs() == before);
	}
	setenv("HOME", home.c_str(), 1);
}

// What a Steam that runs is told: a program "steam" of the test's own stands in for it.
void TheAsking() {
	MadeUpSteam       steam;
	const auto        own  = steam.folder / "own \xC3\xA4";
	const std::string path = std::getenv("PATH") != nullptr ? std::getenv("PATH") : "";
	fs::create_directories(own);
	Write(steam.folder / "bin" / "steam", "#!/bin/sh\nprintf '%s|' \"$#\" \"$@\" > \"${0%/*}/said\"\n: > \"${0%/*}/done\"\n");
	fs::permissions(steam.folder / "bin" / "steam", fs::perms::owner_all);
	steam.here.own    = own;
	steam.here.marker = steam.folder / "marker";
	Error error;
	setenv("PATH", (steam.folder / "nowhere").c_str(), 1);
	CHECK(!AskSteam(steam.here, error) && error.Any());
	setenv("PATH", ((steam.folder / "bin").string() + ":" + path).c_str(), 1);
	CHECK(AskSteam(steam.here, error) && fs::exists(steam.here.marker));
	for (int i = 0; i < 500 && !fs::exists(steam.folder / "bin" / "done"); i++) {
		usleep(10000);
	}
	setenv("PATH", path.c_str(), 1);
	std::string address = own.string() + "/KytyLink.desktop|";
	for (const auto& [sign, code]: {std::pair {" ", "%20"}, {"/", "%2F"}, {"\xC3", "%C3"}, {"\xA4", "%A4"}}) {
		for (size_t at = address.find(sign); at != std::string::npos; at = address.find(sign)) {
			address.replace(at, 1, code);
		}
	}
	CHECK(Read(steam.folder / "bin" / "said") == "1|steam://addnonsteamgame/" + address);
	const auto entry = Read(own / "KytyLink.desktop");
	CHECK(entry.find("\nName=KytyLink\nExec=\"" + PROGRAM + "\"\nIcon=" + (own / "kytylink.png").string() + "\n") != std::string::npos && fs::exists(own / "kytylink.png"));
	steam.here.program = "/home/$(me)/kytylink.sh";
	CHECK(!AskSteam(steam.here, error));
	// Without "steam" the desktop's own way to such an address.
	steam.here.program = "/home/me/kytylink/app/kytylink.sh";
	fs::rename(steam.folder / "bin" / "steam", steam.folder / "bin" / "xdg-open");
	fs::remove(steam.folder / "bin" / "said");
	fs::remove(steam.folder / "bin" / "done");
	setenv("PATH", ((steam.folder / "bin").string()).c_str(), 1);
	CHECK(AskSteam(steam.here, error));
	for (int i = 0; i < 500 && !fs::exists(steam.folder / "bin" / "done"); i++) {
		usleep(10000);
	}
	setenv("PATH", path.c_str(), 1);
	CHECK(Read(steam.folder / "bin" / "said") == "1|steam://addnonsteamgame/" + address);
	// A headset's own list of programs takes no quotes, so there are some only where they are needed.
	CHECK(Read(own / "KytyLink.desktop").find("\nExec=/home/me/kytylink/app/kytylink.sh\n") != std::string::npos);
	CHECK(MenuEntry("A\\B", "/a\"b$c%d\\e`f", "", "/i\\j%k") == R"([Desktop Entry]
Type=Application
Name=A\\B
Exec="/a\\"b\\$c%%d\\\\e\\`f"
Icon=/i\\j%k
Terminal=false
Categories=Game;
)");
	CHECK(MenuEntry("A", "/a b/c", " --x", "/i") == "[Desktop Entry]\nType=Application\nName=A\nExec=\"/a b/c\" --x\nIcon=/i\nTerminal=false\nCategories=Game;\n");
}
#endif

bool g_asks = true;
int  g_asked = 0;
bool AsksIt(const SteamHere& /*here*/, Error& error) {
	g_asked++;
	g_asks ? void() : error.Set("it does not start");
	return g_asks;
}

// A Steam that cannot be closed writes the entry itself; its pictures come when it has.
void Asked() {
	MadeUpSteam steam;
	steam.here.ask = AsksIt;
	g_runs         = true;
	g_asks         = false;
	auto library   = steam.Library();
	library->Add();
	CHECK(Is(*library, SteamEntry::Missing, SteamStep::Failed) && g_asked == 1);
	g_asks = true;
	library->Add();
	library->Add();
	CHECK(Is(*library, SteamEntry::Missing, SteamStep::Asked) && g_asked == 2);
	library->Follow(SECOND_US);
	CHECK(Is(*library, SteamEntry::Missing, SteamStep::Asked) && All(steam.Config()).empty());
	Write(steam.File(), List(FIRST + Entry(1, Four("appid", "\7\0\0\x80"s) + Word("AppName", "KytyLink") + Word("Exe", '"' + PROGRAM + '"'))));
	const auto list = Read(steam.File());
	library->Follow(3 * SECOND_US);
	CHECK(Is(*library, SteamEntry::There) && Read(steam.File()) == list && fs::exists(steam.Config() / "grid" / "2147483655_hero.png"));
}

} // namespace

int main(int argc, char** argv) {
	NoErrorWindows();
	if (argc == 2 && std::strcmp(argv[1], "where") == 0) {
		const auto here = FindSteam("/nowhere");
		std::printf("%s|%s", here.program.string().c_str(), here.options.c_str());
		return 0;
	}
#ifndef _WIN32
	if (argc == 2 && std::strcmp(argv[1], "wait") == 0) {
		usleep(1000000);
		return 0;
	}
#endif
	TheList();
	BrokenLists();
	Accounts();
	Whole();
	Moved();
	WhileItRuns();
	WhichAccount();
	NothingToWriteTo();
	NotWritten();
#ifndef _WIN32
	Links();
	WhatSteamStarts();
	TheAsking();
#endif
	Asked();
	return Result();
}
