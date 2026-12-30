#ifndef KYTYLINK_TESTS_BY_FRAGMENT_H_
#define KYTYLINK_TESTS_BY_FRAGMENT_H_

#include "app/player/gpu.h"
#include "own-name.h"

#include <filesystem>
#include <fstream>

// A folder for PlayerScreen::Use in which it stands how this graphics card unpacks. Empty: no card.
inline std::filesystem::path FolderThatSays(const char* name, const char* how) {
	KytyLink::Gpu   gpu;
	KytyLink::Error error;
	if (!gpu.Begin(nullptr, error)) {
		return {};
	}
	const auto folder = std::filesystem::absolute(OwnName(name));
	std::filesystem::create_directories(folder);
	std::ofstream(folder / "decoder.txt", std::ios::binary) << "2 " << gpu.Name() << ", " << gpu.Driver() << "\n" << how;
	return folder;
}
// It has to be by PyroWave's second way.
inline std::filesystem::path FolderForFragment(const char* name) {
	return FolderThatSays(name, "compute wrong 0\nfragment right 1\nfull-colour right 1\n");
}

#endif // KYTYLINK_TESTS_BY_FRAGMENT_H_
