#include "app/update/placeWindows.h"

#include "app/update/disk.h"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ktmw32.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace KytyLink {

namespace {

namespace fs = std::filesystem;

constexpr DWORD          LOOK_MS = 50;
constexpr const wchar_t* ROOM    = L"kytylink-update"; // in the app's folder: only within one disk a file gets another place in one step
constexpr const wchar_t* PROGRAM = L"kytylink.exe";

// A folder itself, and nothing that leads to another one: no link, and no junction either, which the standard library takes for a folder.
bool IsRealFolder(const fs::path& folder) {
	const DWORD is = GetFileAttributesW(folder.c_str());
	return is != INVALID_FILE_ATTRIBUTES && (is & FILE_ATTRIBUTE_DIRECTORY) != 0 && (is & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
}

// As it stands in the program's file (app/window/version.rc.in). None: it does not say.
std::optional<AppVersion> VersionOf(const fs::path& program) {
	DWORD                ignored = 0;
	std::vector<uint8_t> all(GetFileVersionInfoSizeW(program.c_str(), &ignored));
	void*                at   = nullptr;
	UINT                 size = 0;
	if (all.empty() || GetFileVersionInfoW(program.c_str(), 0, static_cast<DWORD>(all.size()), all.data()) == 0 || VerQueryValueW(all.data(), L"\\", &at, &size) == 0 || size < sizeof(VS_FIXEDFILEINFO)) {
		return std::nullopt;
	}
	const auto& is = *static_cast<const VS_FIXEDFILEINFO*>(at);
	return ReadVersion(std::to_string(HIWORD(is.dwFileVersionMS)) + "." + std::to_string(LOWORD(is.dwFileVersionMS)) + "." + std::to_string(HIWORD(is.dwFileVersionLS)));
}

std::string Said(DWORD code) {
	return "error " + std::to_string(code);
}

fs::path Tar() {
	std::array<wchar_t, MAX_PATH> system = {};
	const UINT                    length = GetSystemDirectoryW(system.data(), static_cast<UINT>(system.size()));
	return length == 0 || length >= system.size() ? fs::path() : fs::path(system.data()) / L"tar.exe";
}

// Windows lets a program that runs be renamed but not overwritten or deleted. So the old files go into a folder of their own, and the new ones into their places: all of them together in one transaction of
// the file system, for the program and its library belong together. Ends the power in the middle of it, none of it has happened. The old ones are deleted at the next start, when nobody runs them any more.
class FolderPlace final: public UpdatePlace {
public:
	explicit FolderPlace(fs::path app): m_app(std::move(app)), m_was(MarkOf(m_app / PROGRAM)) {}

	[[nodiscard]] PackageFor For() const override { return PackageFor::Windows; }
	[[nodiscard]] bool       Installs() const override { return true; }
	[[nodiscard]] fs::path   Program() const override { return m_app / PROGRAM; }

	void Clear() override {
		std::error_code ignored;
		const auto      all = m_app / ROOM;
		if (!IsRealFolder(all)) {
			return;
		}
		std::vector<fs::path> rooms;
		for (fs::directory_iterator at(all, ignored), end; !ignored && at != end; at.increment(ignored)) {
			rooms.push_back(at->path());
		}
		for (const auto& room: rooms) {
			fs::remove_all(room, ignored); // (what another copy of the app still runs from stays)
		}
		fs::remove(all, ignored); // (only when it is empty)
	}

	UpdateFault Begin(const ReleasePackage& package) override {
		Step();
		Clear();
		if (const auto fault = RoomFor(m_app, package.bytes * UNPACKED); fault != UpdateFault::None) {
			return fault;
		}
		if (CreateDirectoryW((m_app / ROOM).c_str(), nullptr) == 0 && GetLastError() != ERROR_ALREADY_EXISTS) {
			return Failed("a folder for the package");
		}
		if (!IsRealFolder(m_app / ROOM)) {
			m_why = "the place for the package leads somewhere else";
			return UpdateFault::NotWritable;
		}
		for (int number = 1;; number++) { // the first one that is free
			m_room = m_app / ROOM / std::to_wstring(number);
			if (CreateDirectoryW(m_room.c_str(), nullptr) != 0) {
				break;
			}
			if (GetLastError() != ERROR_ALREADY_EXISTS || number == MOST_ROOMS) {
				m_room.clear();
				return Failed("a folder for the package");
			}
		}
		Step();
		const auto fault = m_file.Make(m_room / ZIP);
		return fault == UpdateFault::None ? fault : Failed("the package");
	}
	UpdateFault Take(std::span<const uint8_t> piece) override {
		const auto fault = m_file.Write(piece);
		return fault == UpdateFault::None ? fault : Failed("the package");
	}

	UpdateFault Unpack(const AppVersion& version, const std::atomic<bool>& stop) override {
		if (m_file.Finish() != UpdateFault::None) {
			return Failed("the package");
		}
		Step();
		std::error_code error;
		fs::create_directory(m_room / L"new", error);
		if (error) {
			return FaultOf(error.value());
		}
		if (const auto fault = RunTar(stop); fault != UpdateFault::None) {
			return fault;
		}
		Step();
		m_new = m_room / L"new" / fs::path("kytylink-" + TextOf(version) + "-windows");
		if (!fs::is_regular_file(m_new / PROGRAM, error)) {
			return UpdateFault::WrongFile;
		}
		// The files, without their folders. All of it is on the disk before anything of the old version moves.
		m_files.clear();
		for (fs::recursive_directory_iterator at(m_new, error), end; !error && at != end; at.increment(error)) {
			if (at->is_regular_file(error)) {
				m_files.push_back(at->path().lexically_relative(m_new));
				if (!Flush(at->path())) {
					return Failed("the new files");
				}
			}
		}
		return error ? FaultOf(error.value()) : Starts(version, stop);
	}

	UpdateFault Swap(const AppVersion& version, const std::atomic<bool>& /*stop*/) override {
		if (MarkOf(m_app / PROGRAM) != m_was) {
			const auto there = VersionOf(m_app / PROGRAM);
			if (!there) {
				m_why = "another program was put in this one's place";
				return UpdateFault::NotInstalled;
			}
			if (*there >= version) {
				Drop();
				return UpdateFault::None;
			}
		}
		const auto      before = m_room / L"before";
		std::error_code error;
		for (const auto& file: m_files) { // (folders that are there and empty hurt nobody)
			fs::create_directories((before / file).parent_path(), error);
			fs::create_directories((m_app / file).parent_path(), error);
		}
		wchar_t      name[] = L"KytyLink";
		const HANDLE all    = CreateTransaction(nullptr, nullptr, 0, 0, 0, 0, name);
		if (all == INVALID_HANDLE_VALUE) {
			return Failed("the transaction");
		}
		bool done = true;
		for (size_t i = 0; done && i < m_files.size(); i++) {
			const auto place = m_app / m_files[i];
			Step();
			done = MoveFileTransactedW(place.c_str(), (before / m_files[i]).c_str(), nullptr, nullptr, 0, all) != 0 || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
			Step();
			done = done && MoveFileTransactedW((m_new / m_files[i]).c_str(), place.c_str(), nullptr, nullptr, 0, all) != 0;
		}
		Step();
		done            = done && CommitTransaction(all) != 0;
		const DWORD why = GetLastError();
		CloseHandle(all); // (without the commit: all is as it was)
		Step();
		if (!done) {
			SetLastError(why);
			return Failed("the files of the app");
		}
		fs::remove(m_room / ZIP, error);
		fs::remove_all(m_room / L"new", error);
		m_room.clear();
		return UpdateFault::None;
	}

	void Drop() override {
		m_file.Close();
		if (!m_room.empty()) {
			m_room.clear();
			Clear();
		}
	}

private:
	static constexpr uint64_t       UNPACKED   = 5; // times its size it takes at most, with the package itself
	static constexpr int            MOST_ROOMS = 20;
	static constexpr const wchar_t* ZIP        = L"package.zip";

	UpdateFault Failed(const char* what) {
		const DWORD code = GetLastError();
		m_why            = std::string(what) + ": " + Said(code);
		return FaultOf(static_cast<int>(code));
	}

	static bool Flush(const fs::path& file) {
		const HANDLE is = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (is == INVALID_HANDLE_VALUE) {
			return false;
		}
		const bool done = FlushFileBuffers(is) != 0;
		CloseHandle(is);
		return done;
	}

	// By its whole path, in the room, without a shell and without a window, and ended when `stop` comes or so much time has gone by. What it ended with; none: it could not be started.
	std::optional<DWORD> Run(const fs::path& program, std::wstring words, uint64_t most_ms, const std::atomic<bool>& stop) {
		STARTUPINFOW as = {};
		as.cb           = sizeof(as);
		PROCESS_INFORMATION child = {};
		// (It gets this from here: a library that is missing is a number that it ends with, and no box of the system's that somebody has to close.)
		const UINT before = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
		const bool begun  = CreateProcessW(program.c_str(), words.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, m_room.c_str(), &as, &child) != 0;
		const auto code   = GetLastError();
		SetErrorMode(before);
		if (!begun) {
			m_why = program.filename().string() + ": " + Said(code);
			return std::nullopt;
		}
		const ULONGLONG end = GetTickCount64() + most_ms;
		while (WaitForSingleObject(child.hProcess, LOOK_MS) == WAIT_TIMEOUT) {
			if (stop || GetTickCount64() >= end) {
				TerminateProcess(child.hProcess, WAIT_TIMEOUT);
				WaitForSingleObject(child.hProcess, INFINITE);
			}
		}
		DWORD over = 1;
		GetExitCodeProcess(child.hProcess, &over);
		CloseHandle(child.hThread);
		CloseHandle(child.hProcess);
		if (over != 0) {
			m_why = program.filename().string() + " ended with " + std::to_string(over);
		}
		return over;
	}

	UpdateFault Starts(const AppVersion& version, const std::atomic<bool>& stop) {
		if (const auto is = VersionOf(m_new / PROGRAM); is && *is != version) {
			m_why = "the new program says that it is " + TextOf(*is);
			return UpdateFault::NotInstalled;
		}
		return Run(m_new / PROGRAM, L"kytylink.exe " + std::wstring(SELF_CHECK, SELF_CHECK + std::char_traits<char>::length(SELF_CHECK)), SELF_CHECK_MS, stop) == DWORD {0} ? UpdateFault::None : UpdateFault::NotInstalled;
	}

	// The system's own, which knows .zip.
	UpdateFault RunTar(const std::atomic<bool>& stop) {
		const auto over = Run(Tar(), L"tar.exe -xf package.zip -C new", ~uint64_t {0} / 2, stop); // (so that no path of the player's stands here)
		if (!over) {
			return UpdateFault::NotInstalled;
		}
		if (*over != 0) {
			return RoomFor(m_app, uint64_t {1} << 20u) != UpdateFault::None ? UpdateFault::DiskFull : UpdateFault::WrongFile;
		}
		return UpdateFault::None;
	}

	const fs::path                m_app;
	const std::optional<FileMark> m_was; // its program, as this one has found it
	fs::path                      m_room; // in ROOM, of this time
	fs::path                      m_new;  // the package's folder in there
	std::vector<fs::path>         m_files;
	NewFile                       m_file;
};

class OnlySays final: public UpdatePlace {
public:
	[[nodiscard]] PackageFor For() const override { return PackageFor::Windows; }
};

} // namespace

bool IsOurFolder(const fs::path& app) {
	std::error_code error; // (a folder that the program was built in has neither)
	return fs::is_regular_file(app / PROGRAM, error) && fs::is_regular_file(app / L"README.txt", error) && fs::is_directory(app / L"steam-art", error);
}

bool ChangesAtOnce(const fs::path& app) {
	// (Not FILE_SUPPORTS_TRANSACTIONS: a disk that Windows did not start from may lack it until the first transaction there, which works all the same.)
	std::vector<wchar_t>    root(32768);
	std::array<wchar_t, 32> is = {};
	return GetVolumePathNameW(app.c_str(), root.data(), static_cast<DWORD>(root.size())) != 0 && GetVolumeInformationW(root.data(), nullptr, 0, nullptr, nullptr, nullptr, is.data(), static_cast<DWORD>(is.size())) != 0 && std::wstring_view(is.data()) == L"NTFS";
}

std::unique_ptr<UpdatePlace> MakeFolderPlace(const fs::path& app) {
	return std::make_unique<FolderPlace>(app);
}

std::unique_ptr<UpdatePlace> FindUpdatePlace(const fs::path& /*own*/) {
	std::vector<wchar_t> self(32768);
	const DWORD          length = GetModuleFileNameW(nullptr, self.data(), static_cast<DWORD>(self.size()));
	const fs::path       program(length != 0 && length < self.size() ? self.data() : L"");
	const auto           app = program.parent_path();
	std::error_code      error;
	if (program.filename() == PROGRAM && IsOurFolder(app) && ChangesAtOnce(app) && fs::exists(Tar(), error)) {
		return MakeFolderPlace(app);
	}
	return std::make_unique<OnlySays>();
}

bool StartInstead(const fs::path& program, int /*argc*/, char** /*argv*/) {
	std::wstring        words = GetCommandLineW(); // the same as this one was given, as Windows has them: in one piece
	STARTUPINFOW        as    = {};
	as.cb                     = sizeof(as);
	PROCESS_INFORMATION next  = {};
	if (CreateProcessW(program.c_str(), words.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &as, &next) == 0) {
		return false;
	}
	AllowSetForegroundWindow(next.dwProcessId); // (its window comes in front, as this one's was)
	CloseHandle(next.hThread);
	CloseHandle(next.hProcess);
	return true;
}

} // namespace KytyLink
