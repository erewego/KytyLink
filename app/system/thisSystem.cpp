#include "app/system/thisSystem.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_messagebox.h>
#include <SDL3/SDL_stdinc.h>

namespace KytyLink::ThisSystem {

std::filesystem::path OwnFolder() {
	char* own = SDL_GetPrefPath(nullptr, "kytylink"); // makes it
	if (own == nullptr) {
		return {};
	}
	std::filesystem::path folder = std::u8string(reinterpret_cast<const char8_t*>(own));
	SDL_free(own);
	return folder;
}

#ifndef __ANDROID__
std::string Switch(const char* name) {
	const char* const value = SDL_getenv(name);
	return value != nullptr ? value : "";
}

std::filesystem::path OpenFolder() {
	return OwnFolder();
}

// Short, and good to be typed into the system's own window for files.
std::string Shown(const std::filesystem::path& file) {
#ifdef _WIN32
	constexpr const char* NAME = "APPDATA";
	constexpr const char* SAID = "%APPDATA%";
#else
	constexpr const char* NAME = "HOME";
	constexpr const char* SAID = "~";
#endif
	const auto        text = file.u8string();
	const std::string all(text.begin(), text.end());
	const char*       from = SDL_getenv(NAME);
	return from != nullptr && *from != '\0' && all.starts_with(from) ? SAID + all.substr(SDL_strlen(from)) : all;
}

std::string Heat() {
	return {};
}

void ShowFault(const char* why) {
	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "KytyLink", why, nullptr);
}

void KeepWifiAwake(bool /*awake*/) {}
#endif

} // namespace KytyLink::ThisSystem
