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
#include <optional>
#include <string_view>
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

// What an AppImage's runtime has set for this program, and what would be wrong for another one.
constexpr const char* OF_THIS_IMAGE[] = {"APPDIR", "APPIMAGE", "ARGV0", "OWD"};
constexpr const char* UNPACK_IT       = "APPIMAGE_EXTRACT_AND_RUN";

// This program's image was unpacked instead of mounted, because this system has no FUSE: then the next one has to be too.
bool IsUnpackedImage() {
	const char*   mounted = std::getenv("APPDIR");
	struct statfs about   = {};
	return mounted != nullptr && std::getenv("APPIMAGE") != nullptr && statfs(mounted, &about) == 0 && static_cast<long>(about.f_type) != FUSE;
}

class ImagePlace final: public UpdatePlace {
public:
	explicit ImagePlace(fs::path image): m_image(std::move(image)), m_new(m_image.parent_path() / ("." + m_image.filename().string() + ".update")), m_was(MarkOf(m_image)) {}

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

	UpdateFault Unpack(const AppVersion& version, const std::atomic<bool>& stop) override {
		struct stat about = {};
		if (stat(m_image.c_str(), &about) != 0) {
			return Failed("the AppImage that is there", FaultOf(errno));
		}
		Step();
		if (const auto fault = m_file.Finish((about.st_mode & 07777u) | S_IXUSR | S_IRUSR); fault != UpdateFault::None) {
			return Failed("the new AppImage", fault);
		}
		Step();
		const auto is = VersionOf(m_new, stop);
		if (is && *is != version) {
			m_why = "the new AppImage says that it is " + TextOf(*is);
		}
		return is == version ? UpdateFault::None : UpdateFault::NotInstalled;
	}
	UpdateFault Swap(const AppVersion& version, const std::atomic<bool>& stop) override {
		if (MarkOf(m_image) != m_was) {
			const auto there = VersionOf(m_image, stop);
			if (!there) {
				m_why = "another file was put in the AppImage's place; " + m_why;
				return UpdateFault::NotInstalled;
			}
			if (*there >= version) {
				Clear();
				return UpdateFault::None;
			}
		}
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
	static constexpr uint64_t         SPARE     = uint64_t {4} << 20u;
	static constexpr std::string_view SAYS      = "KytyLink ";
	static constexpr size_t           MOST_SAID = 1000;

	// By its own words; none: it does not start here.
	std::optional<AppVersion> VersionOf(const fs::path& image, const std::atomic<bool>& stop) {
		std::string out;
		Child       asked;
		asked.words     = {image.string(), SELF_CHECK};
		asked.variables = OwnVariables();
		asked.most_ms   = SELF_CHECK_MS;
		for (const std::string name: OF_THIS_IMAGE) {
			std::erase_if(asked.variables, [&](const std::string& one) { return one.starts_with(name + "="); });
		}
		if (IsUnpackedImage()) {
			asked.variables.push_back(std::string(UNPACK_IT) + "=1");
		}
		asked.out = [&out](std::span<const uint8_t> piece) {
			out.append(piece.begin(), piece.end());
			return out.size() <= MOST_SAID;
		};
		const int  over = asked.Run(stop);
		const auto line = std::string_view(out).substr(0, out.find('\n'));
		const auto is   = over == 0 && line.starts_with(SAYS) ? ReadVersion(line.substr(SAYS.size())) : std::nullopt;
		if (!is) {
			m_why = image.filename().string() + " does not start here: " + (asked.late ? "no answer" : std::to_string(over)) + ", " + asked.says;
		}
		return is;
	}

	UpdateFault Failed(const char* what, UpdateFault fault) {
		if (fault != UpdateFault::None) {
			m_why = std::string(what) + ": " + std::strerror(errno);
		}
		return fault;
	}

	const fs::path                m_image;
	const fs::path                m_new; // beside it, because only within one file system a file gets another's name in one step
	const std::optional<FileMark> m_was; // the image, as this program has found it
	NewFile                       m_file;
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
		install.words     = {m_program.string(), "--install", "--yes", "--files", "--hidden"}; // (not Steam: its entry leads to the same place as before)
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
	if (std::getenv("APPDIR") != nullptr && std::getenv("APPIMAGE") != nullptr) {
		IsUnpackedImage() ? setenv(UNPACK_IT, "1", 1) : 0;
		for (const char* name: OF_THIS_IMAGE) {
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
