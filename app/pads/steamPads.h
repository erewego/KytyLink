#ifndef KYTYLINK_APP_PADS_STEAMPADS_H_
#define KYTYLINK_APP_PADS_STEAMPADS_H_

#include <filesystem>
#include <string>

namespace KytyLink {

// Whether one of Valve's controllers, or the receiver of one, is there and this user may not open it. SDL has to talk to them itself, and leaves out what it cannot open without a word. Only
// Linux gives such rights to each device (udev); elsewhere it is always false. It reads the system's list and opens no device. The two folders are others in a test.
inline constexpr const char* HID_LISTED  = "/sys/class/hidraw";
inline constexpr const char* HID_DEVICES = "/dev";
bool                         MayNotOpenSteamPad(const std::filesystem::path& listed = HID_LISTED, const std::filesystem::path& devices = HID_DEVICES);

// Something that is the same for all controllers that come by one receiver, and another for each receiver. `path`: SDL_GetGamepadPath's. Empty: the system does not say it. It opens no device.
std::string SteamReceiverOf(const std::string& path, const std::filesystem::path& listed = HID_LISTED);

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_STEAMPADS_H_
