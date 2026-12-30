#include "app/window/windowPlace.h"

#include "app/system/thisSystem.h"

#include <SDL3/SDL_stdinc.h>

namespace KytyLink {

namespace {

constexpr const char* HEADSETS_EDITION = "steamos vr"; // SteamOS for a headset
constexpr const char* GAMESCOPE        = "gamescope";

std::string Said(const char* name) {
	const char* const value = SDL_getenv(name);
	return value != nullptr ? value : "";
}

} // namespace

WindowPlace WindowPlace::Here() {
	WindowPlace place {.edition = ThisSystem::Edition(), .desktop = Said("XDG_CURRENT_DESKTOP"), .display = Said("DISPLAY")};
	place.nested    = !Said("KDE_FULL_SESSION").empty();
	place.gamescope = place.desktop == GAMESCOPE || !Said("GAMESCOPE_WAYLAND_DISPLAY").empty();
	return place;
}

bool WindowPlace::IsHeadset() const {
	return edition == HEADSETS_EDITION;
}

bool WindowPlace::IsDesktop() const {
	return nested || (!desktop.empty() && desktop != GAMESCOPE);
}

} // namespace KytyLink
