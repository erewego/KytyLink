#include "app/system/thisSystem.h"
#include "app/update/place.h"
#include "app/window/appWindow.h"
#include "app/window/selfCheck.h"
#ifdef KYTYLINK_INSTALLS
#include "app/system/programInMemory.h"
#include "app/system/throughSteam.h"
#include "app/window/installWindow.h"
#endif

#include <SDL3/SDL_main.h>

#include <cstdio>
#include <memory>
#include <string>
#include <utility>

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
	if (options.task == Task::SelfCheck) {
		return SelfCheck();
	}
#ifdef KYTYLINK_INSTALLS
	if (options.task != Task::Play) {
		return RunInstall(options);
	}
	options.in_memory = TakeIntoMemory(); // (as long as there is no other thread)
	if (!options.hidden || !options.steam.empty()) { // (hidden, it has nothing to do with the player's Steam)
		options.has_steam = std::make_shared<const SteamHere>(FindSteam(options.steam));
		auto steam        = StartThroughSteam(*options.has_steam, options.plain);
		if (steam.given) {
			std::printf("%s\n", steam.why.c_str());
			return 0;
		}
		options.not_by_steam   = std::move(steam.why);
		options.no_controllers = steam.fails;
	}
#else
	if (options.task != Task::Play) {
		std::printf("%s", USAGE);
		return 2;
	}
#endif
	const auto window = std::make_unique<AppWindow>();
	Error      error;
	if (window->Begin(options, error)) {
		while (window->Step(error)) {
		}
	}
	const std::string report = error.Any() ? window->WhereReport() : "";
	const auto        next   = window->Next();
	window->End();
	if (!next.empty() && !error.Any()) { // a newer version is in this one's place
		return StartInstead(next, argc, argv) ? 0 : Fail("KytyLink is updated. Please start it again.", options.hidden);
	}
	return error.Any() ? Fail((error.Text() + (report.empty() ? "" : "\n\n" + report)).c_str(), options.hidden) : 0;
}
