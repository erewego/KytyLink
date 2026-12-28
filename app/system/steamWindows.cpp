#include "app/system/steamLibrary.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <tlhelp32.h>

#include <array>
#include <string>

namespace KytyLink {

namespace {

std::filesystem::path Program() {
	std::wstring path(32768, L'\0'); // no path is longer
	const DWORD  size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
	return size != 0 && size < path.size() ? path.substr(0, size) : std::wstring();
}

bool SteamRuns() {
	const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (all == INVALID_HANDLE_VALUE) {
		return true; // rather wait than write what is lost
	}
	PROCESSENTRY32W one {};
	one.dwSize = sizeof(one);
	bool runs  = false;
	for (BOOL more = Process32FirstW(all, &one); more != 0 && !runs; more = Process32NextW(all, &one)) {
		runs = lstrcmpiW(one.szExeFile, L"steam.exe") == 0;
	}
	CloseHandle(all);
	return runs;
}

bool Never() {
	return false;
}

} // namespace

// (A junction is neither: it has a kind of its own here.) Whose it is Windows says by whether we may write there.
bool IsOwnFolder(const std::filesystem::path& path) {
	std::error_code error;
	return std::filesystem::symlink_status(path, error).type() == std::filesystem::file_type::directory;
}

bool IsOwnFile(const std::filesystem::path& path) {
	std::error_code error;
	return std::filesystem::symlink_status(path, error).type() == std::filesystem::file_type::regular;
}

SteamHere FindSteam(const std::filesystem::path& instead) {
	SteamHere here;
	here.program = Program();
	here.runs    = Never;
	here.folder  = instead;
	if (!instead.empty()) {
		return here;
	}
	std::array<wchar_t, 1024> folder = {};
	auto                      bytes  = static_cast<DWORD>(sizeof(folder));
	if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, folder.data(), &bytes) == ERROR_SUCCESS) {
		here.folder = folder.data();
	}
	std::array<char, 32> id   = {};
	const DWORD          size = GetEnvironmentVariableA("SteamGameId", id.data(), static_cast<DWORD>(id.size()));
	here.runs                 = SteamRuns;
	here.from_it              = !here.folder.empty() && size != 0 && std::string(id.data()) != "0";
	return here;
}

} // namespace KytyLink
