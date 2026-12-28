#include "app/headset/mayBeThere.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>

#include <array>
#include <cwchar>
#else
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <vector>
#endif

namespace KytyLink {

namespace {

#ifdef _WIN32

std::string Runtime() {
	std::array<char, 1024> path = {};
	if (const DWORD size = GetEnvironmentVariableA("XR_RUNTIME_JSON", path.data(), static_cast<DWORD>(path.size())); size != 0 && size < path.size()) {
		return path.data();
	}
	auto bytes = static_cast<DWORD>(path.size() - 1);
	return RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Khronos\\OpenXR\\1", "ActiveRuntime", RRF_RT_REG_SZ, nullptr, path.data(), &bytes) == ERROR_SUCCESS ? path.data() : "";
}

bool SteamVrRuns() {
	HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (all == INVALID_HANDLE_VALUE) {
		return false;
	}
	PROCESSENTRY32W one {};
	one.dwSize = sizeof(one);
	bool runs  = false;
	for (BOOL more = Process32FirstW(all, &one); more != FALSE && !runs; more = Process32NextW(all, &one)) {
		runs = _wcsicmp(one.szExeFile, L"vrserver.exe") == 0;
	}
	CloseHandle(all);
	return runs;
}

#else

// What the loader would take: the user's choice before the system's.
std::string Runtime() {
	namespace fs = std::filesystem;
	std::vector<fs::path> places;
	const auto            from = [](const char* name) { const char* value = std::getenv(name); return std::string(value != nullptr ? value : ""); };
	if (const auto named = from("XR_RUNTIME_JSON"); !named.empty()) {
		places.emplace_back(named);
	} else {
		constexpr const char* FILE = "openxr/1/active_runtime.json";
		const auto            own  = from("XDG_CONFIG_HOME");
		places = {own.empty() ? fs::path(from("HOME")) / ".config" / FILE : fs::path(own) / FILE, fs::path("/etc/xdg") / FILE, fs::path("/etc") / FILE};
	}
	for (const auto& place: places) {
		if (std::ifstream file(place); file) {
			return std::string(std::istreambuf_iterator<char>(file), {});
		}
	}
	return {};
}

bool SteamVrRuns() {
	std::error_code error;
	for (std::filesystem::directory_iterator at("/proc", error), end; !error && at != end; at.increment(error)) {
		std::string name;
		if (std::ifstream file(at->path() / "comm"); std::getline(file, name) && name == "vrserver") {
			return true;
		}
	}
	return false;
}

#endif

} // namespace

bool IsSteamVr(std::string_view runtime) {
	std::string text(runtime);
	std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return text.find("steamvr") != std::string::npos || text.find("steamxr") != std::string::npos;
}

bool HeadsetMayBeThere() {
	const std::string runtime = Runtime();
	return !runtime.empty() && (!IsSteamVr(runtime) || SteamVrRuns());
}

} // namespace KytyLink
