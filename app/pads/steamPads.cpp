#include "app/pads/steamPads.h"

#ifdef __linux__

#include "app/pads/whichPads.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <fstream>
#include <string>
#include <system_error>
#include <unistd.h>

namespace KytyLink {

namespace {

// Those that SDL has a driver for: the controller of 2015 (cable, receiver, twice Bluetooth), the Deck's, and the one of 2026 (cable, Bluetooth, two receivers).
constexpr std::array<unsigned, 9> PRODUCTS = {0x1102, 0x1142, 0x1105, 0x1106, 0x1205, 0x1302, 0x1303, 0x1304, 0x1305};

// PRODUCTS.size(): none of them.
size_t WhichOf(const std::filesystem::path& listed) {
	std::ifstream in(listed / "device" / "uevent");
	for (std::string line; std::getline(in, line);) {
		unsigned bus = 0, maker = 0, product = 0;
		if (std::sscanf(line.c_str(), "HID_ID=%x:%x:%x", &bus, &maker, &product) == 3) {
			return maker == VALVE ? static_cast<size_t>(std::ranges::find(PRODUCTS, product) - PRODUCTS.begin()) : PRODUCTS.size();
		}
	}
	return PRODUCTS.size();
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

} // namespace KytyLink

#else

namespace KytyLink {

bool MayNotOpenSteamPad(const std::filesystem::path& /*listed*/, const std::filesystem::path& /*devices*/) {
	return false;
}

} // namespace KytyLink

#endif
