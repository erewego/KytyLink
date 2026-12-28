#include "app/system/thisSystem.h"

#include <sys/utsname.h>
#include <unistd.h>

#include <array>
#include <fstream>

namespace KytyLink::ThisSystem {

namespace {

std::string FirstLine(const char* file) {
	std::string   line;
	std::ifstream in(file);
	std::getline(in, line, '\n');
	while (!line.empty() && (line.back() == '\0' || line.back() == ' ')) { // the device tree ends its words as C does
		line.pop_back();
	}
	return line;
}

} // namespace

std::string Model() {
	const std::string maker = FirstLine("/sys/class/dmi/id/sys_vendor");
	const std::string model = FirstLine("/sys/class/dmi/id/product_name");
	const std::string both  = maker + (maker.empty() || model.empty() ? "" : " ") + model;
	return !both.empty() ? both : FirstLine("/proc/device-tree/model");
}

std::string Version() {
	std::string   name = "Linux";
	std::ifstream release("/etc/os-release");
	for (std::string line; std::getline(release, line);) {
		constexpr std::string_view KEY = "PRETTY_NAME=";
		if (line.starts_with(KEY)) {
			name = line.substr(KEY.size());
			std::erase(name, '"');
		}
	}
	utsname kernel {};
	return uname(&kernel) == 0 ? name + ", kernel " + kernel.release : name; // (never kernel.nodename)
}

// (There is no one place that has all three: a Wayland compositor says the brightest at most.)
std::optional<ScreenLight> LightOf(void* /*monitor*/) {
	return std::nullopt;
}

std::string DeviceName() {
	std::array<char, 64> name = {};
	return gethostname(name.data(), name.size() - 1) == 0 && name[0] != '\0' ? name.data() : "KytyLink";
}

} // namespace KytyLink::ThisSystem
