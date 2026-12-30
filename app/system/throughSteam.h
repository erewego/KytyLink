#ifndef KYTYLINK_APP_SYSTEM_THROUGHSTEAM_H_
#define KYTYLINK_APP_SYSTEM_THROUGHSTEAM_H_

#include "app/system/steamLibrary.h"

#include <cstdint>
#include <string>

namespace KytyLink {

// On a Steam Frame the headset's controllers reach only what Steam has started, and Steam's own desktop in there shows an app half of the display's pictures. So a start from that desktop's menu is
// handed over to Steam, which starts the app by its entry, and the one from the menu ends.
struct ThroughSteam {
	bool        given = false; // it is Steam's now
	bool        fails = false; // it should have been: the app opens where it is, and says so
	std::string why;           // what has decided that, for the log; empty: this is no Steam Frame
};

// `plain`: started as the menu's entry does it, without options by hand. It waits for up to `wait_us` until there is an app that Steam has started. A start by Steam never asks Steam again.
ThroughSteam StartThroughSteam(const SteamHere& here, bool plain, uint64_t wait_us = 8'000'000);

// What Steam calls the entry with this number (SteamLibrary::Number) in its addresses.
uint64_t SteamGameOf(uint32_t number);

// Whether Steam has started this app, whose environment says `game`. A desktop within Steam's screen is a program that Steam has started, and may hand on its number to all that is started there: from there
// only the number of this app's own entry counts.
bool HasStarted(SteamHere here, const std::string& game);

// The `start` and the `started` of a Steam Frame (steamLibrary.h).
bool StartBySteam(uint64_t game, Error& error);
bool RunsBySteam(uint64_t game);

} // namespace KytyLink

#endif // KYTYLINK_APP_SYSTEM_THROUGHSTEAM_H_
