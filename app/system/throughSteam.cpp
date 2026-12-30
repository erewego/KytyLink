#include "app/system/throughSteam.h"

#include "transport/ownFile.h"
#include "transport/sleeper.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <unistd.h>

namespace KytyLink {

namespace {

namespace fs = std::filesystem;

constexpr unsigned LOOK_US = 100'000;

// Another start has asked Steam just now, and waits.
bool IsAsked(const fs::path& mark, uint64_t wait_us) {
	std::error_code none;
	const auto      at = fs::last_write_time(mark, none);
	return !none && fs::file_time_type::clock::now() - at < std::chrono::microseconds(wait_us) + std::chrono::seconds(2);
}

// Steam has two numbers for such an entry: its own, and the long one of its addresses. Which of them it tells a program is written down nowhere, so either is taken.
bool IsNumberOf(const std::string& said, uint64_t game) {
	return said == std::to_string(game) || said == std::to_string(game >> 32);
}

} // namespace

uint64_t SteamGameOf(uint32_t number) {
	return uint64_t {number} << 32 | 0x02000000u; // (the low half says that it is none of Steam's own titles)
}

bool HasStarted(SteamHere here, const std::string& game) {
	if (game.empty() || game == "0" || !here.desktop) {
		return !game.empty() && game != "0";
	}
	here.from_it          = false;
	const uint32_t number = MakeSteamLibrary(here)->Number();
	return number != 0 && IsNumberOf(game, SteamGameOf(number));
}

ThroughSteam StartThroughSteam(const SteamHere& here, bool plain, uint64_t wait_us) {
	if (here.start == nullptr) {
		return {};
	}
	if (!plain) {
		return {.why = "options were given by hand"};
	}
	if (here.from_it) {
		return {.why = "Steam has started this app"};
	}
	if (here.folder.empty() || !here.runs()) {
		return {.fails = true, .why = "Steam does not run"};
	}
	const auto library = MakeSteamLibrary(here);
	if (library->Entry() != SteamEntry::There) {
		return {.fails = true, .why = library->TakeNews()};
	}
	if (library->Number() == 0) {
		return {.fails = true, .why = "its entry has no number"};
	}
	// A mark for as long as this waits. A second start from the desktop leaves it to the first one; one that is not from there can only be what Steam has started, though nothing else says so: no circle.
	if (IsAsked(here.asked, wait_us)) {
		return here.desktop ? ThroughSteam {.given = true, .why = "another start has asked Steam just now"} : ThroughSteam {.fails = true, .why = "Steam was asked just now"};
	}
	Error error;
	if (!here.asked.empty()) {
		WriteOwnFile(here.asked, {}, true, error);
		error.Clear();
	}
	const uint64_t game  = SteamGameOf(library->Number());
	bool           given = false;
	if (here.start(game, error)) {
		const uint64_t end = NowUs() + wait_us;
		while (!(given = here.started(game)) && NowUs() < end) {
			usleep(LOOK_US);
		}
	}
	std::error_code ignored;
	fs::remove(here.asked, ignored);
	return given ? ThroughSteam {.given = true, .why = "Steam has started it"} : ThroughSteam {.fails = true, .why = error.Any() ? error.Text() : "Steam was asked, and has started nothing"};
}

bool RunsBySteam(uint64_t game) {
	std::error_code error;
	for (fs::directory_iterator at("/proc", error), end; !error && at != end; at.increment(error)) {
		std::error_code none;
		if (at->path().filename() == std::to_string(getpid()) || fs::read_symlink(at->path() / "exe", none).filename() != "kytylink" || none) {
			continue;
		}
		std::ifstream in(at->path() / "environ", std::ios::binary);
		for (std::string one; std::getline(in, one, '\0');) {
			const auto name = one.substr(0, one.find('=') + 1);
			if ((name == "SteamGameId=" || name == "SteamOverlayGameId=") && IsNumberOf(one.substr(name.size()), game)) {
				return true;
			}
		}
	}
	return false;
}

} // namespace KytyLink
