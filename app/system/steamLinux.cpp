#include "app/system/steamLibrary.h"
#include "app/system/thisSystem.h"
#include "transport/ownFile.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_process.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

extern const unsigned char STEAM_ICON[]; // (part.cmake)
extern const size_t        STEAM_ICON_BYTES;

namespace KytyLink {

namespace {

std::string Told(const char* name) {
	const char* value = std::getenv(name);
	return value != nullptr ? value : "";
}

bool IsOwn(const std::filesystem::path& path, mode_t kind) {
	struct stat about = {};
	return lstat(path.c_str(), &about) == 0 && (about.st_mode & S_IFMT) == kind && about.st_uid == geteuid();
}

// What Steam is to start: not always this file, which may lie in a picture of a disk that goes with the app.
std::filesystem::path Program(std::string& options) {
	std::error_code   error;
	const auto        self  = std::filesystem::read_symlink("/proc/self/exe", error);
	const std::string image = Told("APPIMAGE");
	const std::string shown = Told("APPDIR"); // (another AppImage may have started us, and then it is not our place)
	const bool        apart = self.native().find("/appimage_extracted_") != std::string::npos;
	if (error || !std::filesystem::is_regular_file(self, error)) { // (a newer one has taken its place)
		return {};
	}
	if (apart || (!shown.empty() && self.native().starts_with(shown + "/"))) {
		if (!image.starts_with('/')) {
			return {};
		}
		options = apart ? "--appimage-extract-and-run" : ""; // there is no FUSE here
		return image;
	}
	const auto starter = self.parent_path().parent_path() / "kytylink.sh"; // packages/frame: it says "--headset"
	return std::filesystem::is_regular_file(starter, error) ? starter : self;
}

bool SteamRuns() {
	std::error_code error;
	for (std::filesystem::directory_iterator at("/proc", error), end; !error && at != end; at.increment(error)) {
		const std::string id = at->path().filename().string();
		if (id[0] < '0' || id[0] > '9' || !IsOwn(at->path(), S_IFDIR)) {
			continue;
		}
		std::ifstream in(at->path() / "comm");
		if (std::string name; std::getline(in, name) && name == "steam") {
			return true;
		}
	}
	return false;
}

bool Never() {
	return false;
}

// Valve's headset: its Steam is what one sees there.
bool IsFrame() {
#ifdef __aarch64__
	std::ifstream release("/etc/os-release");
	for (std::string line; std::getline(release, line);) {
		if (line == "ID=steamos" || line == "ID=\"steamos\"") {
			return true;
		}
	}
#endif
	return false;
}

} // namespace

// As SteamOS does it for "Add to Steam" in its file manager (steamos-add-to-steam): an empty file beside an address of Steam's own. The menu's entry has the name and the
// picture; without it Steam would call the app by the name of its file.
bool AskSteam(const SteamHere& here, Error& error) {
	const std::string program = here.program.native();
	const auto        entry   = here.own / "KytyLink.desktop";
	const auto        icon    = here.own / "kytylink.png";
	if (here.own.empty() || (program + icon.native()).find_first_of("\"`$\\%\n") != std::string::npos) {
		error.Set("the app's place has a sign in it that an entry cannot have");
		return false;
	}
	const std::string text = "[Desktop Entry]\nType=Application\nName=KytyLink\nExec=\"" + program + "\"\nIcon=" + icon.native() + "\nTerminal=false\nCategories=Game;\n";
	if (!WriteOwnFile(icon, {STEAM_ICON, STEAM_ICON_BYTES}, true, error) || !WriteOwnFile(entry, {reinterpret_cast<const uint8_t*>(text.data()), text.size()}, true, error)) {
		return false;
	}
	const int marker = open(here.marker.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0644);
	if (marker < 0) {
		error.Set("the file that Steam wants to see cannot be made");
		return false;
	}
	close(marker);
	std::string address = "steam://addnonsteamgame/";
	for (const char c: entry.native()) {
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~') {
			address += c;
		} else {
			std::array<char, 4> code;
			std::snprintf(code.data(), code.size(), "%%%02X", static_cast<unsigned>(static_cast<unsigned char>(c)));
			address += code.data();
		}
	}
	const char* const words[] = {"steam", address.c_str(), nullptr};
	SDL_Process*      steam   = SDL_CreateProcess(words, false);
	if (steam == nullptr) {
		error.Set("\"steam\" does not start");
		return false;
	}
	SDL_DestroyProcess(steam); // (it goes on: it hands the address to the Steam that runs)
	return true;
}

bool IsOwnFolder(const std::filesystem::path& path) {
	return IsOwn(path, S_IFDIR);
}

bool IsOwnFile(const std::filesystem::path& path) {
	return IsOwn(path, S_IFREG);
}

SteamHere FindSteam(const std::filesystem::path& instead) {
	SteamHere here;
	here.program = Program(here.options);
	here.runs    = Never;
	here.folder  = instead;
	if (!instead.empty() || geteuid() == 0) {
		return here;
	}
	// (One that is itself in a sandbox, from Flatpak or Snap, could not start us, and is left alone.)
	for (const char* place: {".steam/steam", ".local/share/Steam"}) {
		std::error_code error;
		const auto      folder = std::filesystem::canonical(std::filesystem::path(Told("HOME")) / place, error);
		if (!error && IsOwnFolder(folder / "userdata")) {
			here.folder = folder;
			break;
		}
	}
	const std::string id = Told("SteamGameId");
	here.runs            = SteamRuns;
	here.from_it         = !here.folder.empty() && !id.empty() && id != "0";
	if (IsFrame()) {
		here.in_vr  = true;
		here.ask    = AskSteam;
		here.marker = "/tmp/addnonsteamgamefile";
		here.own    = ThisSystem::OwnFolder();
	}
	return here;
}

} // namespace KytyLink
