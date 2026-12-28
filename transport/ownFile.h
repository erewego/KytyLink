#ifndef KYTYLINK_TRANSPORT_OWNFILE_H_
#define KYTYLINK_TRANSPORT_OWNFILE_H_

#include "transport/error.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>

namespace KytyLink {

enum class FileIs : uint8_t {
	Read,
	NotThere,
	Unusable // there, and not to be read, too long, or, on Linux, a link, or another user could have read or changed it
};

// Small files that only this user can read. On Linux by their mode. On Windows a file has the rights of its folder: it belongs into the user's profile, where
// other users have none. The folder has to be there. One process at a time writes a file.
FileIs ReadOwnFile(const std::filesystem::path& file, std::span<uint8_t> into, size_t& size, Error& error);
// The file is there whole or not at all, also when the power goes. Without `replace` one that is there stays, and it is an error.
bool WriteOwnFile(const std::filesystem::path& file, std::span<const uint8_t> bytes, bool replace, Error& error);

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_OWNFILE_H_
