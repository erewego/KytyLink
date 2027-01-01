#ifndef KYTYLINK_APP_UPDATE_DISK_H_
#define KYTYLINK_APP_UPDATE_DISK_H_

#include "app/ui/data.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>

namespace KytyLink {

// A file that is not there yet, written piece by piece.
class NewFile {
public:
	NewFile() = default;
	~NewFile() { Close(); }
	NewFile(const NewFile&)            = delete;
	NewFile& operator=(const NewFile&) = delete;

	// One that is there is never written to, and a link is not followed.
	UpdateFault Make(const std::filesystem::path& file);
	UpdateFault Write(std::span<const uint8_t> bytes);
	// All of it is on the disk after this, also when the power goes. Linux: with these rights.
	UpdateFault Finish(unsigned mode = 0600);
	void        Close();

private:
	intptr_t m_file = -1;
};

// Held by one of all programs that want it, and free as soon as that one is over, however it ends. The file stays.
class FileLock {
public:
	FileLock() = default;
	~FileLock() { Free(); }
	FileLock(const FileLock&)            = delete;
	FileLock& operator=(const FileLock&) = delete;

	bool                   Take(const std::filesystem::path& file); // at once. False: another one has it, or the file cannot be made
	void                   Free();
	[[nodiscard]] intptr_t File() const { return m_file; } // -1: not held

private:
	intptr_t m_file = -1;
};

// By this it is seen that somebody has put another file in one's place.
struct FileMark {
	uintmax_t                       bytes = 0;
	std::filesystem::file_time_type written;

	bool operator==(const FileMark&) const = default;
};
std::optional<FileMark> MarkOf(const std::filesystem::path& file); // none: it is not there

// What the player is told when the system has said this about a file.
UpdateFault FaultOf(int system_code);
// DiskFull when there is less room than that where `folder` lies. None also when the system does not say.
UpdateFault RoomFor(const std::filesystem::path& folder, uint64_t bytes);

} // namespace KytyLink

#endif // KYTYLINK_APP_UPDATE_DISK_H_
