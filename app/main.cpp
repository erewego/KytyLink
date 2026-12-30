#include "app/system/thisSystem.h"
#include "app/window/appWindow.h"

#include <SDL3/SDL_main.h>

#include <cstdio>
#include <memory>
#include <string>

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
		KytyLink::ThisSystem::ShowFault(why);
	}
	return 1;
}

} // namespace

int main(int argc, char** argv) {
	using namespace KytyLink;
	WriteWhereItWasTyped();
	Options options;
	if (ThisSystem::ONLY_HEADSET) {
		options.face         = Face::Headset; // (and there is no command line)
		options.picture_test = ThisSystem::Switch("KYTYLINK_PICTURE_TEST") == "1";
	} else if (!ReadOptions(argc - 1, argv + 1, options)) {
		std::printf("%s", USAGE);
		return 2;
	}
	const auto window = std::make_unique<AppWindow>();
	Error      error;
	if (window->Begin(options, error)) {
		while (window->Step(error)) {
		}
	}
	const std::string report = error.Any() ? window->WhereReport() : "";
	window->End();
	return error.Any() ? Fail((error.Text() + (report.empty() ? "" : "\n\n" + report)).c_str(), options.hidden) : 0;
}
