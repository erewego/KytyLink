#include "app/pads/steamPads.h"

#if defined(__linux__) && !defined(__ANDROID__) // (Android is Linux too, and gives such rights by asking the player)

#include "app/pads/whichPads.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <unistd.h>

namespace KytyLink {

namespace {

// Those that SDL has a driver for: the controller of 2015 (cable, receiver, twice Bluetooth), the Deck's, and the one of 2026 (cable, Bluetooth, two receivers).
constexpr std::array<unsigned, 9> PRODUCTS = {0x1102, 0x1142, 0x1105, 0x1106, 0x1205, 0x1302, 0x1303, 0x1304, 0x1305};

// Among PRODUCTS; their number: none of them. The kernel says of each HID device which one it is, in a line of its uevent: "HID_ID=", then bus, maker and product as hexadecimal numbers with a
// colon between them.
size_t WhichOf(const std::filesystem::path& listed) {
	constexpr std::string_view NAME = "HID_ID=";
	std::ifstream              in(listed / "device" / "uevent");
	std::string                line;
	while (std::getline(in, line) && !line.starts_with(NAME)) {
	}
	if (!line.starts_with(NAME)) {
		return PRODUCTS.size();
	}
	std::array<unsigned, 3> numbers = {};
	const char*             at      = line.data() + NAME.size();
	const char* const       end     = line.data() + line.size();
	for (size_t i = 0; i < numbers.size(); i++) {
		const auto [after, error] = std::from_chars(at, end, numbers[i], 16);
		const bool last           = i + 1 == numbers.size();
		if (error != std::errc() || (last ? after != end : after == end || *after != ':')) {
			return PRODUCTS.size();
		}
		at = last ? after : after + 1;
	}
	return numbers[1] == VALVE ? static_cast<size_t>(std::ranges::find(PRODUCTS, numbers[2]) - PRODUCTS.begin()) : PRODUCTS.size();
}

} // namespace

bool MayNotOpenSteamPad(const std::filesystem::path& listed, const std::filesystem::path& devices) {
	// Each is several devices, keyboard and mouse among them. The rules are for all of them alike, so one that can be opened is enough.
	std::array<bool, PRODUCTS.size()> refused = {}, open = {};
	std::error_code                   error;
	for (std::filesystem::directory_iterator at(listed, error), end; !error && at != end; at.increment(error)) {
		const size_t which = WhichOf(at->path());
		if (which == PRODUCTS.size()) {
			continue;
		}
		if (access((devices / at->path().filename()).c_str(), R_OK | W_OK) == 0) {
			open[which] = true;
		} else if (errno == EACCES || errno == EPERM) { // (any other reason is none that rights would help with)
			refused[which] = true;
		}
	}
	for (size_t i = 0; i < PRODUCTS.size(); i++) {
		if (refused[i] && !open[i]) {
			return true;
		}
	}
	return false;
}

// Each controller is an interface of its own there (".../3-2/3-2:1.3/0003:28DE:1304.0007"), and the USB device above them is the receiver.
std::string SteamReceiverOf(const std::string& path, const std::filesystem::path& listed) {
	std::error_code error;
	const auto      device = std::filesystem::canonical(listed / std::filesystem::path(path).filename() / "device", error);
	return error ? std::string() : device.parent_path().parent_path().string();
}

} // namespace KytyLink

#else

#include "app/pads/soundPlaces.h"

namespace KytyLink {

bool MayNotOpenSteamPad(const std::filesystem::path& /*listed*/, const std::filesystem::path& /*devices*/) {
	return false;
}

std::string SteamReceiverOf(const std::string& path, const std::filesystem::path& /*listed*/) {
	const BoxId box = SystemBoxOfPad(path.c_str());
	return box != BoxId {} ? std::string(box.begin(), box.end()) : std::string();
}

} // namespace KytyLink

#endif
