#include "app/window/appWindow.h"

#include <SDL3/SDL_main.h>
#include <SDL3/SDL_messagebox.h>

#include <cstdio>
#include <memory>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

// A program with windows has no console of its own on Windows, but one that was typed there can write into it.
void WriteWhereItWasTyped() {
#ifdef _WIN32
	if (GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) == FILE_TYPE_UNKNOWN && AttachConsole(ATTACH_PARENT_PROCESS)) {
		std::FILE* ignored = nullptr;
		freopen_s(&ignored, "CONOUT$", "w", stdout);
	}
#endif
}

int Fail(const char* why, bool hidden) {
	std::printf("%s\n", why);
	if (!hidden) {
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "KytyLink", why, nullptr);
	}
	return 1;
}

} // namespace

int main(int argc, char** argv) {
	using namespace KytyLink;
	WriteWhereItWasTyped();
	Options options;
	if (!ReadOptions(argc - 1, argv + 1, options)) {
		if (argc == 1) { // from the desktop: nobody would see the text
			return Fail("Start it with --secret FILE until there is pairing", false);
		}
		std::printf("%s", USAGE);
		return 2;
	}
	const auto window = std::make_unique<AppWindow>();
	Error      error;
	if (window->Begin(options, error)) {
		while (window->Step(error)) {
		}
	}
	window->End();
	return error.Any() ? Fail(error.Text(), options.hidden) : 0;
}
