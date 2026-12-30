#include "app/system/steamLibrary.h"
#include "app/system/thisSystem.h"
#include "app/system/throughSteam.h"
#include "transport/ownFile.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_process.h>

#include <algorithm>
#include <array>
#include <cerrno>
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
	const auto starter = self.parent_path().parent_path() / "kytylink.sh"; // packages/frame: it says how the app starts there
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

// An address of Steam's own, for the Steam that runs.
bool Tell(const std::string& address, Error& error) {
	for (const char* const by: {"steam", "xdg-open"}) { // (SteamOS itself does it by the second one, which needs a desktop)
		const char* const words[] = {by, address.c_str(), nullptr};
		if (SDL_Process* steam = SDL_CreateProcess(words, false); steam != nullptr) {
			SDL_DestroyProcess(steam); // (it goes on: it hands the address over)
			return true;
		}
	}
	error.Set("\"steam\" does not start");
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
	const std::string text = MenuEntry("KytyLink", program, "", icon);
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
	return Tell(address, error);
}

bool StartBySteam(uint64_t game, Error& error) {
	return Tell("steam://rungameid/" + std::to_string(game), error);
}

// What a link of ours has taken the place of.
static std::filesystem::path KeptBeside(const std::filesystem::path& at, int number) {
	return at.native() + ".before-kytylink" + (number == 1 ? "" : "-" + std::to_string(number));
}

// Only what is a KytyLink of ours is touched, or what is not there any more, and only below the player's home. A folder that was deleted stays so.
bool LeadOn(const std::string& old, const SteamHere& here, Error& error) {
	const auto        at   = std::filesystem::path(old).lexically_normal();
	const auto        name = at.filename();
	const std::string home = Told("HOME");
	std::error_code   failed;
	const auto        is   = std::filesystem::symlink_status(at, failed).type();
	bool              ours = name == "kytylink.sh" || name == "window.sh" || name == "kytylink" || (!here.own.empty() && at.native().starts_with(here.own.native() + "/"));
	if (is == std::filesystem::file_type::regular && name != "kytylink") { // a script that starts one
		std::string text(4096, '\0');
		std::ifstream(at, std::ios::binary).read(text.data(), static_cast<std::streamsize>(text.size()));
		ours = IsOwnFile(at) && text.starts_with("#!") && text.find("kytylink") != std::string::npos;
	} else if (is != std::filesystem::file_type::not_found && is != std::filesystem::file_type::symlink && !IsOwnFile(at)) {
		ours = false;
	}
	if (!ours || !home.starts_with('/') || !at.native().starts_with(home + "/")) {
		error.Set("the entry in its library starts something that is not ours to change");
		return false;
	}
	if (!std::filesystem::is_directory(at.parent_path(), failed)) {
		error.Set("the entry in its library starts something in a folder that is gone");
		return false;
	}
	std::filesystem::path kept;
	if (is != std::filesystem::file_type::not_found && (is != std::filesystem::file_type::symlink || std::filesystem::read_symlink(at, failed) != here.program)) {
		// (A second name for it, so that there is something at `at` all the time; it takes no place of another file.)
		int number = 1;
		while (link(at.c_str(), KeptBeside(at, number).c_str()) != 0) {
			if (errno != EEXIST || number == 99) {
				error.Set("the file that the entry in its library starts cannot be kept", errno);
				return false;
			}
			number++;
		}
		kept = KeptBeside(at, number);
	}
	const auto link = at.parent_path() / (".kytylink-" + std::to_string(getpid()));
	std::filesystem::create_symlink(here.program, link, failed);
	if (!failed) {
		std::filesystem::rename(link, at, failed);
	}
	if (failed) {
		std::error_code ignored;
		std::filesystem::remove(link, ignored);
		kept.empty() ? false : std::filesystem::remove(kept, ignored);
		error.Set("nothing can be put where the entry in its library looks", failed.value());
	}
	return !failed;
}

void LeadNoMore(const std::filesystem::path& old, const std::filesystem::path& program) {
	std::error_code failed;
	if (old.empty() || !std::filesystem::is_symlink(old, failed) || std::filesystem::read_symlink(old, failed) != program) {
		return;
	}
	int number = 1;
	while (std::filesystem::exists(std::filesystem::symlink_status(KeptBeside(old, number + 1), failed))) {
		number++;
	}
	std::filesystem::rename(KeptBeside(old, number), old, failed); // the last one
	if (failed) {
		std::filesystem::remove(old, failed);
	}
}

// As the specification of such entries has it: a value of theirs,
static std::string EntryValue(std::string_view text) {
	std::string value;
	for (const char c: text) {
		value += c == '\\' ? "\\\\" : c == '\n' ? "\\n" : c == '\t' ? "\\t" : c == '\r' ? "\\r" : std::string(1, c);
	}
	return value;
}

// and before that a word of its "Exec".
static std::string EntryWord(std::string_view text) {
	std::string word = "\"";
	for (const char c: text) {
		word += std::string_view("\"`$\\").find(c) != std::string_view::npos ? "\\" : c == '%' ? "%" : "";
		word += c;
	}
	return word + '"';
}

// A path of plain signs stands without quotes: a Frame's own list of programs takes an entry only so.
std::string MenuEntry(const std::string& name, const std::filesystem::path& program, const std::string& options, const std::filesystem::path& icon) {
	const auto&       path  = program.native();
	const bool        plain = std::ranges::all_of(path, [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || std::string_view("/._+-").find(c) != std::string_view::npos; });
	return "[Desktop Entry]\nType=Application\nName=" + EntryValue(name) + "\nExec=" + (plain ? path : EntryValue(EntryWord(path))) + options + "\nIcon=" + EntryValue(icon.native()) +
	       "\nTerminal=false\nCategories=Game;\n";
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
		here.ask    = AskSteam;
		here.lead   = LeadOn;
		here.marker = "/tmp/addnonsteamgamefile";
		here.own    = ThisSystem::OwnFolder();
		here.desktop = Told("KDE_FULL_SESSION") == "true"; // (Plasma sets it for its session)
		here.from_it = here.from_it && HasStarted(here, id);
		here.start   = StartBySteam;
		here.started = RunsBySteam;
		const std::string runs = Told("XDG_RUNTIME_DIR");
		here.asked             = !runs.empty() && IsOwnFolder(runs) ? std::filesystem::path(runs) / "kytylink-through-steam" : std::filesystem::path();
	}
	return here;
}

} // namespace KytyLink
