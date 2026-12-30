#include "app/system/install.h"

#include "app/system/thisSystem.h"
#include "transport/ownFile.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <span>
#include <string_view>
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

bool IsPackage(const fs::path& folder) {
	return IsOwnFolder(folder) && IsOwnFile(folder / STARTER) && IsOwnFile(folder / "bin" / "kytylink");
}

// Some program runs from there.
bool IsInUse(const fs::path& folder) {
	std::error_code error;
	for (fs::directory_iterator at("/proc", error), end; !error && at != end; at.increment(error)) {
		std::error_code none;
		if (const auto exe = fs::read_symlink(at->path() / "exe", none); !none && exe.native().starts_with(folder.native() + "/")) {
			return true;
		}
	}
	return false;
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

bool PutInPlace(InstallPlaces& places, Error& error) {
	std::error_code failed;
	const auto      app  = places.App();
	auto            from = places.package;
	const auto      old  = places.own / "app-before";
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
		if (const int disk = open(from.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); disk >= 0) { // what is renamed is on the disk, also when the power goes
			syncfs(disk);
			close(disk);
		}
		if (!Exchange(from, app, error)) {
			fs::remove_all(copy, failed);
			return false;
		}
		// The one before: gone, or when it runs, the next time.
		if (!IsInUse(old)) {
			fs::remove_all(old, failed);
		}
		if (fs::exists(from, failed)) {
			if (!IsInUse(from)) {
				fs::remove_all(from, failed);
			} else {
				fs::rename(from, old, failed);
			}
		}
	}
	places.package       = app;
	places.steam.program = app / STARTER;
	places.steam.options.clear();
	return true;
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

bool RemoveApp(const InstallPlaces& places, bool all, Error& error) {
	std::error_code failed;
	const auto      app = places.App();
	if (!IsOwnFolder(places.own) || (fs::exists(app, failed) && !IsPackage(app))) {
		error.Set("that is not KytyLink's folder");
		return false;
	}
	// What an older entry of Steam's was led to it by (steamLinux.cpp).
	auto steam    = places.steam;
	steam.program = app / STARTER;
	if (const fs::path led = MakeSteamLibrary(steam)->Starts(); !led.empty() && fs::is_symlink(led, failed) && fs::read_symlink(led, failed) == app / STARTER) {
		fs::remove(led, failed);
		fs::remove(led.parent_path(), failed); // (only if nothing else is in it)
	}
	for (const auto& file: {places.menu / ENTRY, places.menu / REMOVER, places.own / "KytyLink.desktop", places.own / ICON, places.own / "install.txt", places.own / "install.lock"}) {
		fs::remove(file, failed);
	}
	fs::remove_all(places.own / "app-before", failed);
	fs::remove_all(all ? places.own : app, failed);
	if (failed) {
		error.Set("not all of it could be removed", failed.value());
		return false;
	}
	return true;
}

Install::Install(InstallPlaces places): m_places(std::move(places)), m_lines {{"Installing"}} {}

void Install::Follow(uint64_t now_us) {
	switch (m_step) {
		case Step::Begin: m_step = Step::Files; break; // (it is seen once before)
		case Step::Files:
			Files();
			m_until = now_us + STEAM_ANSWERS_US;
			break;
		case Step::Steam: Steam(now_us); break;
		case Step::Over: break;
	}
}

void Install::Files() {
	Error error;
	if (!PutInPlace(m_places, error)) {
		m_why      = error.Text();
		m_lines[0] = {"Not installed", InstallLine::Is::Fault};
		m_lines.push_back({m_why, InstallLine::Is::Fault});
		m_next   = "Nothing was changed. If there is little room left, make some. Then open the install file again.";
		m_failed = true;
		m_step   = Step::Over;
		return;
	}
	m_lines[0] = {"Installed", InstallLine::Is::Done};
	if (!PutIntoMenu(m_places, error)) { // it can be started all the same
		m_why = error.Text();
		m_lines.push_back({"Not in the menu", InstallLine::Is::Fault});
	}
	m_lines.push_back({"Adding to Steam"});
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
	constexpr const char* BY_HAND = "In Steam choose Add a Non-Steam Game, then KytyLink.";
	if (m_steam->Entry() == SteamEntry::There) {
		m_steam->AddPictures(); // (one that was made by hand has none)
		m_lines.back() = {"Added to Steam", InstallLine::Is::Done};
		m_next         = "Start KytyLink from Steam.";
		m_step         = Step::Over;
		std::error_code ignored;
		fs::remove(m_places.asked, ignored);
	} else if (m_steam->Entry() == SteamEntry::NoSteam) {
		NotInSteam("Steam was not found", BY_HAND);
	} else if (m_steam->Step() == SteamStep::Failed) {
		m_steam->Entry() == SteamEntry::Moved ? NotInSteam("Steam has another KytyLink", "Remove that one from Steam, then open the install file again.") : NotInSteam("Not added to Steam", BY_HAND);
	} else if (m_steam->Step() == SteamStep::CloseFirst) { // (not in a headset)
		m_lines.back().text = "Close Steam, then it is added";
		if (now_us >= m_until) {
			NotInSteam("Not added: Steam runs", "Close Steam, then open the install file again.");
		}
	} else if (now_us >= m_until) {
		NotInSteam("Steam was asked, and has not answered", "Look for KytyLink in Steam. If it is not there: Add a Non-Steam Game, then KytyLink.");
	}
}

void Install::NotInSteam(const char* why, const char* next) {
	m_lines.back() = {why, InstallLine::Is::Fault};
	m_next         = next;
	m_step         = Step::Over;
}

} // namespace KytyLink
