#include "app/system/thisSystem.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstdlib>

namespace KytyLink::ThisSystem {

namespace {

std::string FromRegistry(const char* key, const char* name) {
	std::array<char, 256> text  = {};
	auto                  bytes = static_cast<DWORD>(text.size() - 1);
	return RegGetValueA(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, nullptr, text.data(), &bytes) == ERROR_SUCCESS ? text.data() : "";
}

} // namespace

std::string Model() {
	const std::string maker = FromRegistry("HARDWARE\\DESCRIPTION\\System\\BIOS", "SystemManufacturer");
	const std::string model = FromRegistry("HARDWARE\\DESCRIPTION\\System\\BIOS", "SystemProductName");
	return maker + (maker.empty() || model.empty() ? "" : " ") + model;
}

std::string Version() {
	constexpr const char* KEY   = "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
	const std::string     build = FromRegistry(KEY, "CurrentBuildNumber");
	const std::string     named = FromRegistry(KEY, "DisplayVersion");
	return std::string(std::atoi(build.c_str()) >= 22000 ? "Windows 11" : "Windows 10") + (named.empty() ? "" : " " + named) + ", build " + build; // (its own name for 11 is 10)
}

std::string DeviceName() {
	std::array<char, 256> name = {};
	const DWORD           size = GetEnvironmentVariableA("COMPUTERNAME", name.data(), static_cast<DWORD>(name.size()));
	return size != 0 && size < name.size() ? name.data() : "KytyLink";
}

} // namespace KytyLink::ThisSystem
