#ifndef KYTYLINK_TESTS_BY_FRAGMENT_H_
#define KYTYLINK_TESTS_BY_FRAGMENT_H_

#include "app/player/gpu.h"

#include <filesystem>
#include <fstream>

// A folder for PlayerScreen::Use in which it stands that this graphics card has to unpack by PyroWave's second way. Empty: no card.
inline std::filesystem::path FolderForFragment(const char* name) {
	KytyLink::Gpu   gpu;
	KytyLink::Error error;
	if (!gpu.Begin(nullptr, error)) {
		return {};
	}
	const auto folder = std::filesystem::absolute(name);
	std::filesystem::create_directories(folder);
	std::ofstream(folder / "decoder.txt", std::ios::binary) << "2 " << gpu.Name() << ", " << gpu.Driver() << "\ncompute wrong 0\nfragment right 1\nfull-colour right 1\n";
	return folder;
}

#endif // KYTYLINK_TESTS_BY_FRAGMENT_H_
