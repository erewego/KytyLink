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
// Swap changes it in one step of the file system's. So whatever ends the program, and whenever, one whole version is there and starts. What lies about after that Clear takes away at the next start.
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
	// The package is the right one. `stop`: it is not wanted any more.
	virtual UpdateFault Unpack(const AppVersion& /*version*/, const std::atomic<bool>& /*stop*/) { return UpdateFault::NotInstalled; }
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

// `own`: the app's folder for what it keeps. Never null.
std::unique_ptr<UpdatePlace> FindUpdatePlace(const std::filesystem::path& own);

// The program there takes this one's place, with the same words behind it; this one has ended everything that it had. It comes back only when that fails (on Windows it always does: the new one runs
// beside it then, and true says so).
bool StartInstead(const std::filesystem::path& program, int argc, char** argv);

} // namespace KytyLink

#endif // KYTYLINK_APP_UPDATE_PLACE_H_
