#ifndef KYTYLINK_APP_UPDATE_PLACE_H_
#define KYTYLINK_APP_UPDATE_PLACE_H_

#include "app/ui/data.h"
#include "app/update/release.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace KytyLink {

// Where this app lies, and how a newer one gets there: one file for each system. The order is Begin, Take until the package is whole, Unpack, Swap; before Swap nothing of the app that is there was touched, and
// Swap changes it in one step of the file system's. So whatever ends the program, and whenever, one whole version is there. What lies about after that Clear takes away at the next start.
//
// The new one is started once before it takes the old one's place: with SELF_CHECK, or in a Steam Frame as its own installer. So one that this system cannot load, because its C library is too old or a library
// is missing, changes nothing. Whether its window opens and a picture comes is not tried.
//
// In the thread that Updater has for it.
class UpdatePlace {
public:
	virtual ~UpdatePlace() = default;

	[[nodiscard]] virtual PackageFor For() const = 0;
	// False: started in another way than from one of our packages, or not allowed to install on this system. Then the rest is not called.
	[[nodiscard]] virtual bool Installs() const { return false; }
	// What an earlier time has left.
	virtual void Clear() {}
	// A place for a package of so many bytes.
	virtual UpdateFault Begin(const ReleasePackage& /*package*/) { return UpdateFault::NotInstalled; }
	virtual UpdateFault Take(std::span<const uint8_t> /*piece*/) { return UpdateFault::NotInstalled; }
	// The package is the right one; and the new app starts here. `stop`: it is not wanted any more.
	virtual UpdateFault Unpack(const AppVersion& /*version*/, const std::atomic<bool>& /*stop*/) { return UpdateFault::NotInstalled; }
	// None also when somebody has put this version or a higher one there by hand meanwhile: that one stays. NotInstalled when it cannot be told what was put there.
	virtual UpdateFault Swap(const AppVersion& /*version*/, const std::atomic<bool>& /*stop*/) { return UpdateFault::NotInstalled; }
	// What Begin and the others have made goes again, except for what Swap has put in its place.
	virtual void Drop() {}
	// What is started then, in place of this program.
	[[nodiscard]] virtual std::filesystem::path Program() const { return {}; }
	// For the log: what went wrong, in the words of whoever knows.
	[[nodiscard]] const std::string& Why() const { return m_why; }

	// For a test: called before each step that changes something on the disk.
	std::function<void()> step;

protected:
	void Step() const { step ? step() : void(); }

	std::string m_why;
};

// What a new version is told by the one before it (app/window/selfCheck.h). Every later one has to know this, and in a Steam Frame "--install --yes --files --hidden".
inline constexpr const char* SELF_CHECK    = "--self-check";
inline constexpr uint32_t    SELF_CHECK_MS = 60'000; // at most: without FUSE an AppImage is unpacked first, and the system may look through what is new to it

// `own`: the app's folder for what it keeps. Never null.
std::unique_ptr<UpdatePlace> FindUpdatePlace(const std::filesystem::path& own);

// The program there takes this one's place, with the same words behind it; this one has ended everything that it had. It comes back only when that fails (on Windows it always does: the new one runs
// beside it then, and true says so).
bool StartInstead(const std::filesystem::path& program, int argc, char** argv);

} // namespace KytyLink

#endif // KYTYLINK_APP_UPDATE_PLACE_H_
