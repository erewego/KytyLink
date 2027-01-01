#include "app/system/install.h"

#include "app/system/thisSystem.h"
#include "transport/ownFile.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <span>
#include <sys/file.h>
#include <unistd.h>
#include <utility>

extern const unsigned char STEAM_ICON[]; // (part.cmake)
extern const size_t        STEAM_ICON_BYTES;

namespace KytyLink {

namespace {

namespace fs = std::filesystem;

constexpr uint64_t STEAM_ANSWERS_US = 20'000'000;
constexpr uint64_t STEAM_LOOK_US    = 1'000'000;

constexpr const char* STARTER = "kytylink.sh";
constexpr const char* ENTRY   = "kytylink.desktop"; // (as the window is called: so a desktop knows its icon)
constexpr const char* REMOVER = "kytylink-remove.desktop";
constexpr const char* ICON    = "kytylink.png";
constexpr const char* VERSION = "version";
constexpr const char* BEFORE  = "app-before";
constexpr const char* LOCK    = "install.lock"; // (install.sh holds it while it runs)

bool IsPackage(const fs::path& folder) {
	return IsOwnFolder(folder) && IsOwnFile(folder / STARTER) && IsOwnFile(folder / "bin" / "kytylink");
}

// Another program than this one runs from there.
bool IsInUse(const fs::path& folder) {
	std::error_code error;
	const auto      real   = fs::canonical(folder, error); // (/proc has the paths without links, and a home may be behind one)
	const auto      inside = (error ? folder : real).native() + "/";
	for (fs::directory_iterator at("/proc", error), end; !error && at != end; at.increment(error)) {
		std::error_code none;
		if (const auto exe = fs::read_symlink(at->path() / "exe", none); !none && exe.native().starts_with(inside) && at->path().filename() != std::to_string(getpid())) {
			return true;
		}
	}
	return false;
}

std::vector<fs::path> Those(const fs::path& own, std::string_view begin) {
	std::vector<fs::path> all;
	std::error_code       error;
	for (fs::directory_iterator at(own, error), end; !error && at != end; at.increment(error)) {
		if (at->path().filename().native().starts_with(begin)) {
			all.push_back(at->path());
		}
	}
	return all;
}

bool Rename(const fs::path& from, const fs::path& to, Error& error) {
	std::error_code failed;
	fs::rename(from, to, failed);
	if (failed) {
		error.Set("the package cannot be put in its place", failed.value());
	}
	return !failed;
}

// Whatever happens, `to` is the old one or the new one. The old one is at `from` after it, if there was one.
bool Exchange(const fs::path& from, const fs::path& to, Error& error) {
	if (!fs::exists(to)) {
		return Rename(from, to, error);
	}
	if (renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_EXCHANGE) == 0) {
		return true;
	}
	if (errno != EINVAL && errno != ENOSYS) {
		error.Set("the package cannot be put in its place", errno);
		return false;
	}
	// A kind of disk that cannot do it at once: there is none for a moment.
	const fs::path between = to.native() + ".old";
	std::error_code ignored;
	fs::remove_all(between, ignored);
	if (!Rename(to, between, error)) {
		return false;
	}
	if (!Rename(from, to, error)) {
		fs::rename(between, to, ignored);
		return false;
	}
	fs::rename(between, from, ignored);
	return true;
}

bool WriteText(const fs::path& file, const std::string& text, Error& error) {
	return WriteOwnFile(file, {reinterpret_cast<const uint8_t*>(text.data()), text.size()}, true, error);
}

} // namespace

bool FindInstallPlaces(const fs::path& steam_instead, InstallPlaces& places, Error& error) {
	std::error_code failed;
	const auto      self = fs::read_symlink("/proc/self/exe", failed);
	places.package       = self.parent_path().parent_path();
	if (failed || !IsPackage(places.package)) {
		error.Set("this KytyLink is not from the package for a Steam Frame");
		return false;
	}
	places.own = (ThisSystem::OwnFolder() / "").parent_path(); // without the slash
	if (places.own.empty() || !IsOwnFolder(places.own)) {
		error.Set("there is no folder of this user's for it");
		return false;
	}
	places.menu        = places.own.parent_path() / "applications";
	const char* runs   = std::getenv("XDG_RUNTIME_DIR");
	places.asked       = runs != nullptr && IsOwnFolder(runs) ? fs::path(runs) / "kytylink-asked-steam" : fs::path();
	places.steam       = FindSteam(steam_instead);
	places.steam.from_it = false; // a desktop that Steam has started hands its number on to all that is started there
	return true;
}

std::string InstalledVersion(const InstallPlaces& places) {
	std::string version;
	std::ifstream(places.App() / VERSION) >> version;
	return version.size() < 32 && version.find_first_not_of("0123456789.") == std::string::npos ? version : "";
}

int CompareVersions(std::string_view a, std::string_view b) {
	const auto next = [](std::string_view& rest) {
		const auto part   = rest.substr(0, rest.find('.'));
		unsigned   number = 0;
		std::from_chars(part.data(), part.data() + part.size(), number);
		rest.remove_prefix(std::min(rest.size(), part.size() + 1));
		return number;
	};
	while (!a.empty() || !b.empty()) {
		const unsigned x = next(a);
		const unsigned y = next(b);
		if (x != y) {
			return x < y ? -1 : 1;
		}
	}
	return 0;
}

bool PutInPlace(InstallPlaces& places, Error& error) {
	std::error_code failed;
	const auto      app  = places.App();
	auto            from = places.package;
	if (from != app) {
		if (fs::is_symlink(app, failed)) {
			error.Set("the app's place is a link");
			return false;
		}
		fs::path copy;
		if (!from.native().starts_with(places.own.native() + "/")) { // unpacked by hand somewhere else: that stays as it is
			copy = from = places.own / "app-new";
			fs::remove_all(copy, failed);
			fs::copy(places.package, copy, fs::copy_options::recursive | fs::copy_options::copy_symlinks, failed);
			if (failed) {
				std::error_code ignored;
				fs::remove_all(copy, ignored);
				error.Set("the package cannot be copied", failed.value());
				return false;
			}
		}
		if (!places.version.empty() && !WriteText(from / VERSION, places.version + "\n", error)) {
			fs::remove_all(copy, failed);
			return false;
		}
		if (const int disk = open(from.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); disk >= 0) { // what is renamed is on the disk, also when the power goes
			syncfs(disk);
			close(disk);
		}
		if (!Exchange(from, app, error)) {
			fs::remove_all(copy, failed);
			return false;
		}
		// Those before: gone, or while they run, the next time. (The last one is of an Exchange that was cut off.)
		for (auto olders = Those(places.own, BEFORE); const auto& old: olders) {
			IsInUse(old) ? 0 : fs::remove_all(old, failed);
		}
		fs::remove_all(app.native() + ".old", failed);
		if (fs::exists(from, failed) && !IsInUse(from)) {
			fs::remove_all(from, failed);
		} else if (fs::exists(from, failed)) {
			auto old = places.own / BEFORE;
			for (int number = 2; fs::exists(old, failed); number++) {
				old = places.own / (BEFORE + ("-" + std::to_string(number)));
			}
			fs::rename(from, old, failed);
		}
	}
	places.package       = app;
	places.steam.program = app / STARTER;
	places.steam.options.clear();
	return true;
}

void ClearOlders(const fs::path& own) {
	std::error_code error;
	if (!fs::exists(own / "app", error)) { // then one of them may be all that there is
		return;
	}
	std::vector<fs::path> folders = {own / "app-new", own / "app.old"};
	for (const char* begin: {BEFORE, "down."}) {
		for (auto those = Those(own, begin); auto& folder: those) {
			folders.push_back(std::move(folder));
		}
	}
	for (const auto& folder: folders) {
		IsInUse(folder) ? 0 : fs::remove_all(folder, error);
	}
}

bool PutIntoMenu(const InstallPlaces& places, Error& error) {
	std::error_code failed;
	fs::create_directories(places.menu, failed);
	const auto icon    = places.own / ICON;
	const auto starter = places.App() / STARTER;
	// (Without "Remove" in the headset's own list of programs: that takes only what starts without words behind it.)
	return WriteOwnFile(icon, {STEAM_ICON, STEAM_ICON_BYTES}, true, error) && WriteText(places.menu / ENTRY, MenuEntry("KytyLink", starter, "", icon) + "StartupWMClass=kytylink\n", error) &&
	       WriteText(places.menu / REMOVER, MenuEntry("Remove KytyLink", starter, " --remove", icon), error);
}

Removal RemoveApp(const InstallPlaces& places, bool all, Error& error) {
	std::error_code failed;
	const auto      app = places.App();
	if (!IsOwnFolder(places.own) || (fs::exists(app, failed) && !IsPackage(app))) {
		error.Set("that is not KytyLink's folder");
		return Removal::Failed;
	}
	struct Lock { // until all is gone
		int file;
		~Lock() { file >= 0 ? close(file) : 0; }
	} const lock {open((places.own / LOCK).c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600)};
	if (lock.file >= 0 && flock(lock.file, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK) {
		error.Set("it is being installed");
		return Removal::Installing;
	}
	std::vector<fs::path> folders = {app, places.own / "app-new", app.native() + ".old"};
	for (const char* begin: {BEFORE, "down."}) {
		for (auto those = Those(places.own, begin); auto& folder: those) {
			folders.push_back(std::move(folder));
		}
	}
	if (std::ranges::any_of(folders, IsInUse)) {
		error.Set("KytyLink runs");
		return Removal::Open;
	}
	const auto gone = [&](const fs::path& what) {
		std::error_code why;
		if (fs::remove_all(what, why); why && !error.Any()) { // the first one says the most
			error.Set("not all of it could be removed", why.value());
		}
	};
	// What an older entry of Steam's was led to it by.
	auto steam    = places.steam;
	steam.program = app / STARTER;
	LeadNoMore(MakeSteamLibrary(steam)->Starts(), steam.program);
	for (const auto& folder: folders) {
		gone(folder);
	}
	for (const auto& file: {places.menu / ENTRY, places.menu / REMOVER, places.own / "KytyLink.desktop", places.own / ICON, places.own / "install.txt", places.own / LOCK}) {
		gone(file);
	}
	all ? gone(places.own) : void();
	return error.Any() ? Removal::Failed : Removal::Done;
}

Install::Install(InstallPlaces places, InstallAnswer before): m_places(std::move(places)), m_before(before), m_lines {{"Installing"}} {}

void Install::Follow(uint64_t now_us) {
	switch (m_step) {
		case Step::Begin: m_step = Step::Look; break; // (it is seen once before)
		case Step::Look:
			m_step = Step::Files;
			if (const auto there = InstalledVersion(m_places); !m_places.version.empty() && CompareVersions(m_places.version, there) < 0) {
				if (m_before != InstallAnswer::Older) {
					m_question = "KytyLink " + m_places.version;
					m_yes      = "Install older";
					m_lines[0] = {there + " installed", InstallLine::Is::Fault};
					m_next     = "This file has the older " + m_places.version + ".";
					m_step     = Step::Ask;
				}
			} else if (m_before == InstallAnswer::None) {
				std::error_code ignored;
				const bool      same = !there.empty() && CompareVersions(m_places.version, there) == 0;
				const bool      any  = fs::exists(m_places.App(), ignored);
				m_question           = same ? "Install again?" : any ? "Update KytyLink?" : "Install KytyLink " + m_places.version + "?";
				m_yes                = any && !same ? "Update" : "Install";
				m_next               = same  ? "KytyLink " + there + " is installed. "
				                       : any ? (there.empty() ? "An older one" : there) + " is installed, this is " + m_places.version + ". "
				                             : "";
				m_next += "It goes into your home folder and into Steam.";
				m_lines.clear();
				m_step = Step::Ask;
			}
			break;
		case Step::Ask: break;
		case Step::Files:
			Files();
			m_until = now_us + STEAM_ANSWERS_US;
			break;
		case Step::Steam: Steam(now_us); break;
		case Step::Over: break;
	}
}

void Install::Answer(bool yes) {
	if (!Asks()) {
		return;
	}
	m_step = yes ? Step::Files : Step::Over;
	if (yes) {
		m_lines = {{"Installing"}};
		m_next.clear();
	} else if (m_lines.empty()) {
		m_lines  = {{"Not installed", InstallLine::Is::Fault}};
		m_next   = "Nobody can be asked here. With --yes it installs without asking.";
		m_failed = true;
	} else {
		m_next += " To have that one, remove KytyLink first."; // (for when nobody could be asked)
		m_failed = true;
	}
}

void Install::Files() {
	Error error;
	if (!PutInPlace(m_places, error)) {
		m_why      = error.Text();
		m_lines[0] = {"Not installed", InstallLine::Is::Fault};
		m_next     = "Make some room, then open the file again.";
		m_failed = true;
		m_step   = Step::Over;
		return;
	}
	m_lines[0] = {"Installed", InstallLine::Is::Done};
	if (!PutIntoMenu(m_places, error)) { // it can be started all the same
		m_why = error.Text();
		m_lines.push_back({"No menu entry", InstallLine::Is::Fault});
	}
	if (m_places.files_only) {
		m_next = "Start KytyLink again.";
		m_step = Step::Over;
		return;
	}
	m_lines.push_back({"Asking Steam"});
	m_steam = MakeSteamLibrary(m_places.steam);
	m_step  = Step::Steam;
	std::error_code ignored;
	if (m_steam->Entry() == SteamEntry::Missing && !m_places.asked.empty() && fs::exists(m_places.asked, ignored)) {
		return; // it was asked before, and has perhaps not written it down yet: asked once more it would have two
	}
	m_steam->Add();
	if (m_steam->Step() == SteamStep::Asked && !m_places.asked.empty()) {
		Error none;
		WriteText(m_places.asked, "", none);
	}
}

void Install::Steam(uint64_t now_us) {
	m_steam->Follow(now_us);
	if (const auto news = m_steam->TakeNews(); !news.empty()) {
		m_why = "Steam: " + news;
	}
	if (m_steam->Entry() == SteamEntry::Missing && m_steam->Step() == SteamStep::None && now_us >= m_look_at) { // asked before: is it there by now?
		m_look_at = now_us + STEAM_LOOK_US;
		m_steam   = MakeSteamLibrary(m_places.steam);
	}
	constexpr const char* BY_HAND = "In Steam: Add a Non-Steam Game, KytyLink.";
	if (m_steam->Entry() == SteamEntry::There) {
		m_steam->AddPictures(); // (one that was made by hand has none)
		m_lines.back() = {"In Steam", InstallLine::Is::Done};
		m_next         = "Start KytyLink from Steam.";
		if (const auto starts = fs::path(m_steam->Starts()).lexically_normal(); !starts.empty() && !starts.native().starts_with(m_places.own.native() + "/")) { // its link and its picture lie there
			const char* home   = std::getenv("HOME");
			auto        folder = starts.parent_path().native();
			if (home != nullptr && folder.starts_with(std::string(home) + "/")) {
				folder.replace(0, std::string_view(home).size(), "~");
			}
			m_next = "Start it from Steam. Keep the folder " + folder + ".";
		}
		m_next += m_steam->PicturesWait() ? " Its pictures show after the headset restarts." : "";
		m_step         = Step::Over;
		std::error_code ignored;
		fs::remove(m_places.asked, ignored);
	} else if (m_steam->Entry() == SteamEntry::NoSteam) {
		NotInSteam("No Steam", BY_HAND);
	} else if (m_steam->Step() == SteamStep::Failed) {
		m_steam->Entry() == SteamEntry::Moved ? NotInSteam("Old entry", "Remove KytyLink from Steam, then open the file again.") : NotInSteam("Not in Steam", BY_HAND);
	} else if (m_steam->Step() == SteamStep::CloseFirst) { // (not in a headset)
		m_lines.back().text = "Close Steam";
		if (now_us >= m_until) {
			NotInSteam("Steam is open", "Close Steam, then open the file again.");
		}
	} else if (now_us >= m_until) {
		NotInSteam("No answer", "Look in Steam. If KytyLink is not there: Add a Non-Steam Game.");
	}
}

void Install::NotInSteam(const char* why, const char* next) {
	m_lines.back() = {why, InstallLine::Is::Fault};
	m_next         = next;
	m_step         = Step::Over;
}

} // namespace KytyLink
