#ifndef KYTYLINK_APP_PADS_STEAMPADS_H_
#define KYTYLINK_APP_PADS_STEAMPADS_H_

#include <filesystem>

namespace KytyLink {

// Whether one of Valve's controllers, or the receiver of one, is there and this user may not open it. SDL has to talk to them itself, and leaves out what it cannot open without a word. Only
// Linux gives such rights to each device (udev); elsewhere it is always false. It reads the system's list and opens no device. The two folders are others in a test.
bool MayNotOpenSteamPad(const std::filesystem::path& listed = "/sys/class/hidraw", const std::filesystem::path& devices = "/dev");

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_STEAMPADS_H_
