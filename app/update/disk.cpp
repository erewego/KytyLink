#include "app/update/disk.h"

#include <algorithm>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace KytyLink {

UpdateFault RoomFor(const std::filesystem::path& folder, uint64_t bytes) {
	std::error_code error;
	const auto      room = std::filesystem::space(folder, error);
	return !error && room.available < bytes ? UpdateFault::DiskFull : UpdateFault::None;
}

std::optional<FileMark> MarkOf(const std::filesystem::path& file) {
	std::error_code error;
	FileMark        mark;
	mark.bytes   = std::filesystem::file_size(file, error);
	mark.written = error ? mark.written : std::filesystem::last_write_time(file, error);
	return error ? std::nullopt : std::optional(mark);
}

#ifdef _WIN32

namespace {
HANDLE HandleOf(intptr_t file) {
	return reinterpret_cast<HANDLE>(file);
}
} // namespace

UpdateFault FaultOf(int system_code) {
	switch (system_code) {
		case ERROR_DISK_FULL:
		case ERROR_HANDLE_DISK_FULL:
		case ERROR_DISK_QUOTA_EXCEEDED: return UpdateFault::DiskFull;
		default: return system_code >= ERROR_INVALID_TRANSACTION && system_code < ERROR_CTX_WINSTATION_NAME_INVALID ? UpdateFault::NotInstalled : UpdateFault::NotWritable; // (the first ones are about transactions)
	}
}

UpdateFault NewFile::Make(const std::filesystem::path& file) {
	Close();
	const HANDLE made = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (made == INVALID_HANDLE_VALUE) {
		return FaultOf(static_cast<int>(GetLastError()));
	}
	m_file = reinterpret_cast<intptr_t>(made);
	return UpdateFault::None;
}

UpdateFault NewFile::Write(std::span<const uint8_t> bytes) {
	while (!bytes.empty()) {
		DWORD written = 0;
		if (WriteFile(HandleOf(m_file), bytes.data(), static_cast<DWORD>(std::min<size_t>(bytes.size(), size_t {1} << 20u)), &written, nullptr) == 0 || written == 0) {
			return FaultOf(static_cast<int>(GetLastError()));
		}
		bytes = bytes.subspan(written);
	}
	return UpdateFault::None;
}

UpdateFault NewFile::Finish(unsigned /*mode*/) {
	const bool done  = FlushFileBuffers(HandleOf(m_file)) != 0;
	const auto fault = done ? UpdateFault::None : FaultOf(static_cast<int>(GetLastError()));
	Close();
	return fault;
}

void NewFile::Close() {
	m_file != -1 ? CloseHandle(HandleOf(m_file)) : 0;
	m_file = -1;
}

bool FileLock::Take(const std::filesystem::path& file) {
	Free();
	const HANDLE held = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); // (shared with nobody)
	m_file            = held == INVALID_HANDLE_VALUE ? -1 : reinterpret_cast<intptr_t>(held);
	return m_file != -1;
}

void FileLock::Free() {
	m_file != -1 ? CloseHandle(HandleOf(m_file)) : 0;
	m_file = -1;
}

#else

UpdateFault FaultOf(int system_code) {
	switch (system_code) {
		case ENOSPC:
		case EDQUOT:
		case EFBIG: return UpdateFault::DiskFull;
		default: return UpdateFault::NotWritable;
	}
}

UpdateFault NewFile::Make(const std::filesystem::path& file) {
	Close();
	m_file = open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
	return m_file >= 0 ? UpdateFault::None : FaultOf(errno);
}

UpdateFault NewFile::Write(std::span<const uint8_t> bytes) {
	while (!bytes.empty()) {
		const ssize_t written = write(static_cast<int>(m_file), bytes.data(), bytes.size());
		if (written > 0) {
			bytes = bytes.subspan(static_cast<size_t>(written));
		} else if (written == 0 || errno != EINTR) {
			return FaultOf(written == 0 ? EIO : errno);
		}
	}
	return UpdateFault::None;
}

UpdateFault NewFile::Finish(unsigned mode) {
	const int file = static_cast<int>(m_file);
	int       code = fchmod(file, mode) == 0 && fsync(file) == 0 ? 0 : errno;
	m_file         = -1;
	code           = close(file) != 0 && code == 0 ? errno : code; // (some file systems say only now that there was no room)
	return code == 0 ? UpdateFault::None : FaultOf(code);
}

void NewFile::Close() {
	m_file >= 0 ? close(static_cast<int>(m_file)) : 0;
	m_file = -1;
}

bool FileLock::Take(const std::filesystem::path& file) {
	Free();
	m_file = open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
	if (m_file >= 0 && flock(static_cast<int>(m_file), LOCK_EX | LOCK_NB) != 0) {
		Free();
	}
	return m_file >= 0;
}

void FileLock::Free() {
	m_file >= 0 ? close(static_cast<int>(m_file)) : 0;
	m_file = -1;
}

#endif

} // namespace KytyLink
