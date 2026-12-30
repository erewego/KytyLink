#ifndef KYTYLINK_APP_SYSTEM_INSTALL_H_
#define KYTYLINK_APP_SYSTEM_INSTALL_H_

#include "app/system/steamLibrary.h"
#include "transport/error.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// The package of a Steam Frame puts itself into the player's home: "kytylink --install", which packages/frame/install.sh starts when it has fetched the package. All of it lies below
// ~/.local/share, needs no rights, and is always at the same place, so that Steam's entry stays right with a newer version.
//
//   kytylink/       the app's own folder: key, pairing, settings, report. Nothing here touches them
//   kytylink/app/   the package, and its version
//   applications/   two entries of the menu: KytyLink, and Remove KytyLink
namespace KytyLink {

struct InstallPlaces {
	std::filesystem::path package; // the folder that this program was unpacked into, with kytylink.sh and bin/kytylink
	std::filesystem::path own;     // the app's
	std::filesystem::path menu;
	std::filesystem::path asked;   // a file that is gone when nobody is signed in any more: Steam was asked to take the app since then. Empty: not remembered
	SteamHere             steam;
	std::string           version; // of this package; empty: neither looked at nor written down

	[[nodiscard]] std::filesystem::path App() const { return own / "app"; }
};

// `steam_instead`: a folder in place of the player's Steam, for a test. False: this program is not from such a package, or there is no home.
bool FindInstallPlaces(const std::filesystem::path& steam_instead, InstallPlaces& places, Error& error);

// Of what is there now; empty: not known.
std::string InstalledVersion(const InstallPlaces& places);
// Below 0: `a` is the older one. They are numbers with points between them.
int CompareVersions(std::string_view a, std::string_view b);
// The package goes where it stays, in place of an older one: whole or not at all. `places.package` is that place then, and Steam is to start what is there.
bool PutInPlace(InstallPlaces& places, Error& error);
bool PutIntoMenu(const InstallPlaces& places, Error& error);
enum class Removal : uint8_t { Done, Open, Installing, Failed }; // Open: KytyLink runs, Installing: it is being installed. In both cases nothing was touched
// All that is named above. `all`: the app's own folder too. Steam's entry can only be removed in Steam.
Removal RemoveApp(const InstallPlaces& places, bool all, Error& error);

struct InstallLine {
	enum class Is : uint8_t { Waits, Done, Fault };
	std::string text;
	Is          is = Is::Waits;
};

// It goes on by itself, step by step, so that a window can say how far it is.
class Install {
public:
	explicit Install(InstallPlaces places);

	void Follow(uint64_t now_us);
	// A newer version is there, and this one goes in its place only if the player says so.
	[[nodiscard]] bool Asks() const { return m_step == Step::Ask; }
	void               Answer(bool older);

	[[nodiscard]] const std::vector<InstallLine>& Lines() const { return m_lines; }
	[[nodiscard]] const std::string&              Next() const { return m_next; } // what the player does now; empty until it is over
	[[nodiscard]] bool                            IsOver() const { return m_step == Step::Over; }
	[[nodiscard]] bool                            Failed() const { return m_failed; } // the app is not there, or an older one still is
	[[nodiscard]] const std::string&              Why() const { return m_why; }       // for the log

private:
	enum class Step : uint8_t { Begin, Look, Ask, Files, Steam, Over };

	void Files();
	void Steam(uint64_t now_us);
	void NotInSteam(const char* why, const char* next);

	InstallPlaces                 m_places;
	std::unique_ptr<SteamLibrary> m_steam;
	std::vector<InstallLine>      m_lines;
	std::string                   m_next;
	std::string                   m_why;
	Step                          m_step     = Step::Begin;
	uint64_t                      m_until    = 0; // Steam has so long to answer
	uint64_t                      m_look_at  = 0;
	bool                          m_failed   = false;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_SYSTEM_INSTALL_H_
