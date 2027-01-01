#include "app/update/placeLinux.h"

#include "app/system/install.h"
#include "app/update/child.h"
#include "app/update/disk.h"

#include <array>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <linux/close_range.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <unistd.h>
#include <vector>

namespace KytyLink {

namespace {

namespace fs = std::filesystem;

constexpr long FUSE = 0x65735546; // FUSE_SUPER_MAGIC of linux/magic.h

// A name is on the disk only after this.
void SyncFolder(const fs::path& folder) {
	if (const int file = open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); file >= 0) {
		fsync(file);
		close(file);
	}
}

class ImagePlace final: public UpdatePlace {
public:
	explicit ImagePlace(fs::path image): m_image(std::move(image)), m_new(m_image.parent_path() / ("." + m_image.filename().string() + ".update")) {}

	[[nodiscard]] PackageFor For() const override { return PackageFor::Linux; }
	[[nodiscard]] bool       Installs() const override { return true; }
	[[nodiscard]] fs::path   Program() const override { return m_image; }

	void Clear() override { IsOwnFile(m_new) ? unlink(m_new.c_str()) : 0; } // (the name is ours alone)

	UpdateFault Begin(const ReleasePackage& package) override {
		Step();
		Clear();
		const auto folder = m_image.parent_path();
		if (access(folder.c_str(), W_OK) != 0) {
			return Failed("the AppImage's folder", FaultOf(errno));
		}
		if (const auto fault = RoomFor(folder, package.bytes + SPARE); fault != UpdateFault::None) {
			return fault;
		}
		Step();
		return Failed("the new AppImage", m_file.Make(m_new));
	}
	UpdateFault Take(std::span<const uint8_t> piece) override { return Failed("the new AppImage", m_file.Write(piece)); }

	UpdateFault Unpack(const AppVersion& /*version*/, const std::atomic<bool>& /*stop*/) override {
		struct stat about = {};
		if (stat(m_image.c_str(), &about) != 0) {
			return Failed("the AppImage that is there", FaultOf(errno));
		}
		Step();
		return Failed("the new AppImage", m_file.Finish((about.st_mode & 07777u) | S_IXUSR | S_IRUSR));
	}
	UpdateFault Swap(const AppVersion& /*version*/, const std::atomic<bool>& /*stop*/) override {
		Step();
		if (rename(m_new.c_str(), m_image.c_str()) != 0) { // (this program goes on from the old file, which has no name any more)
			return Failed("the AppImage", FaultOf(errno));
		}
		Step();
		SyncFolder(m_image.parent_path());
		return UpdateFault::None;
	}
	void Drop() override {
		m_file.Close();
		Clear();
	}

private:
	static constexpr uint64_t SPARE = uint64_t {4} << 20u;

	UpdateFault Failed(const char* what, UpdateFault fault) {
		if (fault != UpdateFault::None) {
			m_why = std::string(what) + ": " + std::strerror(errno);
		}
		return fault;
	}

	const fs::path m_image;
	const fs::path m_new; // beside it, because only within one file system a file gets another's name in one step
	NewFile        m_file;
};

// The same way as packages/frame/install.sh, and the same lock: the package is unpacked beside the app, and the program in there puts itself in its place (Install, app/system/install.cpp). So there is one
// swap, and a new version that does not even start changes nothing.
class FramePlace final: public UpdatePlace {
public:
	explicit FramePlace(fs::path own): m_own(std::move(own)) {}

	[[nodiscard]] PackageFor For() const override { return PackageFor::Frame; }
	[[nodiscard]] bool       Installs() const override { return true; }
	[[nodiscard]] fs::path   Program() const override { return m_own / "app" / "kytylink.sh"; }

	void Clear() override {
		if (FileLock lock; lock.Take(m_own / "install.lock")) { // else it is being installed
			ClearOlders(m_own);
		}
	}

	UpdateFault Begin(const ReleasePackage& package) override {
		if (!m_lock.Take(m_own / "install.lock")) {
			return UpdateFault::Busy;
		}
		ClearOlders(m_own);
		if (const auto fault = RoomFor(m_own, package.bytes * UNPACKED); fault != UpdateFault::None) {
			return fault;
		}
		Step();
		std::string name = (m_own / ("down." + std::to_string(getpid()) + ".XXXXXX")).string();
		if (mkdtemp(name.data()) == nullptr) {
			return Failed("a folder for the package", FaultOf(errno));
		}
		m_down    = name;
		m_package = m_down / package.file;
		Step();
		return Failed("the package", m_file.Make(m_package));
	}
	UpdateFault Take(std::span<const uint8_t> piece) override { return Failed("the package", m_file.Write(piece)); }

	UpdateFault Unpack(const AppVersion& version, const std::atomic<bool>& stop) override {
		if (const auto fault = m_file.Finish(); fault != UpdateFault::None) {
			return Failed("the package", fault);
		}
		Step();
		Child tar;
		tar.words     = {access("/usr/bin/tar", X_OK) == 0 ? "/usr/bin/tar" : "/bin/tar", "-C", m_down.string(), "-xzf", m_package.string()};
		tar.variables = {"PATH=/usr/bin:/bin"}; // (it starts gzip)
		if (tar.Run(stop) != 0) {
			m_why = "tar: " + tar.says;
			return RoomFor(m_down, SPARE) != UpdateFault::None ? UpdateFault::DiskFull : UpdateFault::WrongFile;
		}
		Step();
		unlink(m_package.c_str());
		m_program = m_down / ("kytylink-" + TextOf(version) + "-frame") / "bin" / "kytylink";
		return IsOwnFile(m_program) ? UpdateFault::None : UpdateFault::WrongFile;
	}
	UpdateFault Swap(const AppVersion& version, const std::atomic<bool>& stop) override {
		Step();
		Child install;
		install.words     = {m_program.string(), "--install", "--yes", "--hidden"};
		install.variables = OwnVariables();
		install.keeps     = static_cast<int>(m_lock.File()); // so that nobody else begins while it is at it, also when this program ends before it
		install.stays     = true;
		const int over    = install.Run(stop);
		if (install.stopped) { // the app is being closed, and this goes on alone
			m_down.clear();
		}
		std::string there;
		std::ifstream(m_own / "app" / "version") >> there;
		if (there != TextOf(version)) { // what it ends with says also whether Steam knows it, which is not asked here
			m_why = "the new version's --install ended with " + std::to_string(over) + ": " + install.says;
			return RoomFor(m_own, SPARE) != UpdateFault::None ? UpdateFault::DiskFull : UpdateFault::NotInstalled;
		}
		Step();
		Drop();
		return UpdateFault::None;
	}
	void Drop() override {
		m_file.Close();
		if (std::error_code ignored; !m_down.empty()) {
			fs::remove_all(m_down, ignored);
		}
		m_down.clear();
		m_lock.Free();
	}

private:
	static constexpr uint64_t UNPACKED = 5; // times its size it takes at most, with the package itself (0.1.2: 3.4)
	static constexpr uint64_t SPARE    = uint64_t {1} << 20u;

	UpdateFault Failed(const char* what, UpdateFault fault) {
		if (fault != UpdateFault::None) {
			m_why = std::string(what) + ": " + std::strerror(errno);
		}
		return fault;
	}

	const fs::path m_own;
	fs::path       m_down;
	fs::path       m_package;
	fs::path       m_program;
	NewFile        m_file;
	FileLock       m_lock;
};

class OnlySays final: public UpdatePlace {
public:
	[[nodiscard]] PackageFor For() const override {
#ifdef __aarch64__
		return PackageFor::Frame;
#else
		return PackageFor::Linux;
#endif
	}
};

} // namespace

std::unique_ptr<UpdatePlace> MakeImagePlace(const fs::path& image) {
	return std::make_unique<ImagePlace>(image);
}

std::unique_ptr<UpdatePlace> MakeFramePlace(const fs::path& own) {
	return std::make_unique<FramePlace>(own);
}

fs::path ImageOf(const fs::path& program, const char* image, const char* mounted) {
	// Whoever is started from an AppImage's terminal or file manager gets these two as well: they are ours only when this program lies in there.
	if (image == nullptr || mounted == nullptr || *image != '/' || *mounted != '/') {
		return {};
	}
	std::error_code error;
	const auto      folder = fs::canonical(mounted, error);
	const auto      file   = error ? fs::path() : fs::canonical(image, error);
	if (error || !program.native().starts_with(folder.native() + "/") || !IsOwnFile(file)) {
		return {};
	}
	std::array<char, 11> first = {};
	std::ifstream(file, std::ios::binary).read(first.data(), first.size());
	return std::memcmp(first.data(), "\x7f" "ELF", 4) == 0 && std::memcmp(first.data() + 8, "AI\x02", 3) == 0 ? file : fs::path(); // (the marks of an AppImage of the second kind)
}

std::unique_ptr<UpdatePlace> FindUpdatePlace(const fs::path& own) {
	std::error_code error;
	const auto      program = fs::read_symlink("/proc/self/exe", error);
	if (const auto folder = (own / "").parent_path(); !error && !folder.empty() && program == fs::canonical(folder, error) / "app" / "bin" / "kytylink") {
		return MakeFramePlace(folder);
	}
	if (const auto image = ImageOf(program, std::getenv("APPIMAGE"), std::getenv("APPDIR")); !image.empty()) {
		return MakeImagePlace(image);
	}
	return std::make_unique<OnlySays>();
}

bool StartInstead(const fs::path& program, int argc, char** argv) {
	std::string         path = program.string();
	std::vector<char*>  words = {path.data()};
	// kytylink.sh says this one itself, and then what it was given.
	const int first = argc > 1 && program.extension() == ".sh" && std::strcmp(argv[1], "--fullscreen") == 0 ? 2 : 1;
	for (int i = first; i < argc; i++) {
		words.push_back(argv[i]);
	}
	words.push_back(nullptr);
	if (const char* mounted = std::getenv("APPDIR"); mounted != nullptr && std::getenv("APPIMAGE") != nullptr) {
		// One that was unpacked instead of mounted, because this system has no FUSE, has to be again.
		if (struct statfs about {}; statfs(mounted, &about) == 0 && static_cast<long>(about.f_type) != FUSE) {
			setenv("APPIMAGE_EXTRACT_AND_RUN", "1", 1);
		}
		for (const char* name: {"APPDIR", "APPIMAGE", "ARGV0", "OWD"}) {
			unsetenv(name);
		}
	}
	sigset_t none;
	sigemptyset(&none);
	sigprocmask(SIG_SETMASK, &none, nullptr);
	signal(SIGPIPE, SIG_DFL);
	std::fflush(nullptr);
	// In place, so that Steam goes on taking it for the program that it has started. No open file goes along: the old image is let go of only when nobody has one of its files.
	syscall(SYS_close_range, 3u, ~0u, CLOSE_RANGE_CLOEXEC);
	execv(path.c_str(), words.data());
	return false;
}

} // namespace KytyLink
