#include "app/system/thisSystem.h"

#include <sys/utsname.h>
#include <unistd.h>

#include <array>
#include <fstream>
#include <string_view>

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

// What the system says of itself (os-release(5)). `key`: with its "=".
std::string OfRelease(std::string_view key) {
	std::string   value;
	std::ifstream release("/etc/os-release");
	for (std::string line; std::getline(release, line);) {
		if (line.starts_with(key)) {
			value = line.substr(key.size());
			std::erase(value, '"');
		}
	}
	return value;
}

} // namespace

std::string Model() {
	const std::string maker = FirstLine("/sys/class/dmi/id/sys_vendor");
	const std::string model = FirstLine("/sys/class/dmi/id/product_name");
	const std::string both  = maker + (maker.empty() || model.empty() ? "" : " ") + model;
	return !both.empty() ? both : FirstLine("/proc/device-tree/model");
}

std::string Version() {
	const std::string own  = OfRelease("PRETTY_NAME=");
	const std::string name = !own.empty() ? own : "Linux";
	utsname           kernel {};
	return uname(&kernel) == 0 ? name + ", kernel " + kernel.release : name; // (never kernel.nodename)
}

std::string Edition() {
	const std::string kind = OfRelease("VARIANT_ID=");
	return kind.empty() ? "" : OfRelease("ID=") + " " + kind;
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
