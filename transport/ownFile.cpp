#include "transport/ownFile.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace KytyLink {

namespace {

constexpr char NOT_READ[]    = "the file cannot be read";
constexpr char NOT_WRITTEN[] = "the file cannot be written";
constexpr char TOO_LONG[]    = "the file is longer than it can be";
constexpr char THERE[]       = "the file is there already";

std::filesystem::path Beside(const std::filesystem::path& file) {
	auto beside = file;
	beside += ".new";
	return beside;
}

} // namespace

#ifdef _WIN32

FileIs ReadOwnFile(const std::filesystem::path& file, std::span<uint8_t> into, size_t& size, Error& error) {
	size            = 0;
	const HANDLE in = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (in == INVALID_HANDLE_VALUE) {
		const DWORD code = GetLastError();
		if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) {
			return FileIs::NotThere;
		}
		error.Set(NOT_READ, static_cast<int>(code));
		return FileIs::Unusable;
	}
	LARGE_INTEGER all  = {};
	DWORD         got  = 0;
	const bool    fits = GetFileSizeEx(in, &all) != 0 && static_cast<uint64_t>(all.QuadPart) <= into.size();
	const bool    ok   = fits && ReadFile(in, into.data(), static_cast<DWORD>(all.QuadPart), &got, nullptr) != 0 && got == static_cast<DWORD>(all.QuadPart);
	CloseHandle(in);
	if (!ok) {
		error.Set(fits ? NOT_READ : TOO_LONG);
		return FileIs::Unusable;
	}
	size = got;
	return FileIs::Read;
}

bool WriteOwnFile(const std::filesystem::path& file, std::span<const uint8_t> bytes, bool replace, Error& error) {
	const auto   beside  = Beside(file);
	const HANDLE out     = CreateFileW(beside.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	DWORD        written = 0;
	if (out == INVALID_HANDLE_VALUE) {
		error.Set(NOT_WRITTEN, static_cast<int>(GetLastError()));
		return false;
	}
	bool ok = WriteFile(out, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) != 0 && written == bytes.size() && FlushFileBuffers(out) != 0;
	int  code = ok ? 0 : static_cast<int>(GetLastError());
	CloseHandle(out);
	if (ok && MoveFileExW(beside.c_str(), file.c_str(), MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0)) == 0) {
		code = static_cast<int>(GetLastError());
		ok   = false;
	}
	if (!ok) {
		if (code == ERROR_ALREADY_EXISTS || code == ERROR_FILE_EXISTS) {
			error.Set(THERE);
		} else {
			error.Set(NOT_WRITTEN, code);
		}
		DeleteFileW(beside.c_str());
	}
	return ok;
}

#else

namespace {

int Rename(const std::filesystem::path& from, const std::filesystem::path& to) {
	return rename(from.c_str(), to.c_str()) == 0 ? 0 : errno;
}

// To where nothing is yet: link, unlike rename, does not take the place of a file that is there. Android gives no app the right to it, and some file systems do not
// have it. There we look first: another start of this program just in between would be needed for a file to be lost.
int MoveTo(const std::filesystem::path& from, const std::filesystem::path& to) {
	if (link(from.c_str(), to.c_str()) == 0) {
		return 0;
	}
	if (errno != EPERM && errno != EACCES && errno != EOPNOTSUPP && errno != ENOSYS) {
		return errno;
	}
	struct stat about = {};
	if (lstat(to.c_str(), &about) == 0) {
		return EEXIST;
	}
	return errno == ENOENT ? Rename(from, to) : errno;
}

} // namespace

FileIs ReadOwnFile(const std::filesystem::path& file, std::span<uint8_t> into, size_t& size, Error& error) {
	size         = 0;
	const int in = open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
	if (in < 0) {
		if (errno == ENOENT) {
			return FileIs::NotThere;
		}
		error.Set(NOT_READ, errno);
		return FileIs::Unusable;
	}
	struct stat about = {};
	const char* wrong = nullptr;
	if (fstat(in, &about) != 0 || !S_ISREG(about.st_mode)) {
		wrong = NOT_READ;
	} else if (about.st_uid != geteuid() || (about.st_mode & 077) != 0) {
		wrong = "the file is another user's, or others can read it: it is not to be trusted";
	}
	while (wrong == nullptr) {
		uint8_t       more = 0; // to see that nothing is left when `into` is full
		const bool    full = size == into.size();
		const ssize_t got  = full ? read(in, &more, 1) : read(in, into.data() + size, into.size() - size);
		if (got == 0) {
			break;
		}
		if (got < 0 && errno == EINTR) {
			continue;
		}
		wrong = got < 0 ? NOT_READ : full ? TOO_LONG : nullptr;
		size += wrong == nullptr ? static_cast<size_t>(got) : 0;
	}
	close(in);
	if (wrong != nullptr) {
		size = 0;
		error.Set(wrong);
		return FileIs::Unusable;
	}
	return FileIs::Read;
}

bool WriteOwnFile(const std::filesystem::path& file, std::span<const uint8_t> bytes, bool replace, Error& error) {
	const auto beside = Beside(file);
	unlink(beside.c_str()); // what a program left that was stopped while it wrote
	const int out = open(beside.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
	if (out < 0) {
		error.Set(NOT_WRITTEN, errno);
		return false;
	}
	int code = 0;
	while (!bytes.empty() && code == 0) {
		const ssize_t written = write(out, bytes.data(), bytes.size());
		if (written > 0) {
			bytes = bytes.subspan(static_cast<size_t>(written));
		} else if (written == 0 || errno != EINTR) {
			code = written == 0 ? EIO : errno;
		}
	}
	if (code == 0 && fsync(out) != 0) {
		code = errno;
	}
	if (close(out) != 0 && code == 0) {
		code = errno;
	}
	if (code == 0) {
		code = replace ? Rename(beside, file) : MoveTo(beside, file);
	}
	if (code != 0 || !replace) {
		unlink(beside.c_str());
	}
	if (code != 0) {
		error.Set(code == EEXIST ? THERE : NOT_WRITTEN, code == EEXIST ? 0 : code);
		return false;
	}
	// The name as well is on the disk only after this. A system that cannot do it for a folder has done what it can.
	if (const int folder = open(file.has_parent_path() ? file.parent_path().c_str() : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC); folder >= 0) {
		fsync(folder);
		close(folder);
	}
	return true;
}

#endif

} // namespace KytyLink
