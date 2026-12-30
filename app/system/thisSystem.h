#ifndef KYTYLINK_APP_SYSTEM_THISSYSTEM_H_
#define KYTYLINK_APP_SYSTEM_THISSYSTEM_H_

#include "protocol/screenLight.h"

#include <filesystem>
#include <optional>
#include <string>

// What each system does in its own way: one file for each (thisSystemWindows.cpp and so on), and a new system needs no more than another one. All else
// is the same everywhere: the window, the pads and the sound are SDL's, the clock is NowUs() (transport/sleeper.h).
namespace KytyLink::ThisSystem {

// The device is a headset and nothing else: no window beside it, no command line, and nobody to see a message box.
#ifdef __ANDROID__
inline constexpr bool ONLY_HEADSET = true;
#else
inline constexpr bool ONLY_HEADSET = false;
#endif

// This app's own folder, which other programs have no business in; made if it is not there. Empty: there is none.
std::filesystem::path OwnFolder();
// Where the player gets at a file: the same, but for a headset, where it is one that a computer sees by cable.
std::filesystem::path OpenFolder();
// Such a file as the player looks for it.
std::string Shown(const std::filesystem::path& file);

// For the report. Nothing of it tells one owner's device from another's: no name that he gave it, no serial number.
std::string Model();
std::string Version();
// Which of its system's kinds this one is, for what is made for one kind alone: its short name and that of the kind, "steamos vr". Empty: it has no such names.
std::string Edition();
std::string Heat(); // empty: the system does not say
// Of a screen in HDR, how bright and how dark it goes. `monitor`: as the system has it (Windows: HMONITOR). None: the system does not say it, or what cannot be.
std::optional<ScreenLight> LightOf(void* monitor);

// The app cannot go on, and this is why.
void ShowFault(const char* why);

// A switch for trying things out, "KYTYLINK_..."; empty: it is not set. On a computer it is a variable of the environment. An app on Android has none that somebody could set: there it is the
// system's property "debug.kytylink..." with the rest of the name in small letters, which a computer sets by cable (adb shell setprop) until the headset starts anew. Not for each picture.
std::string Switch(const char* name);

// What a host is told, so that its owner knows which one it is.
std::string DeviceName();

// While a title plays: Wi-Fi does not save power between two packets, which would make many of them late. Finding needs nothing of the kind: the answers come to
// this device alone (session/finder.h).
void KeepWifiAwake(bool awake);

} // namespace KytyLink::ThisSystem

#endif // KYTYLINK_APP_SYSTEM_THISSYSTEM_H_
