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
	bool                  files_only = false; // nothing of Steam's is asked or written: an app that updates itself, for the entry there leads to the same place as before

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
// What an install that was cut off has left in `own`, and the versions before, unless one of them still runs. Only for whoever holds install.lock there.
void ClearOlders(const std::filesystem::path& own);
bool PutIntoMenu(const InstallPlaces& places, Error& error);
enum class Removal : uint8_t { Done, Open, Installing, Failed }; // Open: KytyLink runs, Installing: it is being installed. In both cases nothing was touched
// All that is named above. `all`: the app's own folder too. Steam's entry can only be removed in Steam.
Removal RemoveApp(const InstallPlaces& places, bool all, Error& error);

struct InstallLine {
	enum class Is : uint8_t { Waits, Done, Fault };
	std::string text;
	Is          is = Is::Waits;
};

// What the player has said before: nothing; that it is to be installed; and that also in place of a newer version.
enum class InstallAnswer : uint8_t { None, Yes, Older };

// It goes on by itself, step by step, so that a window can say how far it is. Nothing is put anywhere before the player has said yes.
class Install {
public:
	explicit Install(InstallPlaces places, InstallAnswer before = InstallAnswer::None);

	void Follow(uint64_t now_us);
	// One question, and what is there now is in it. packages/frame/install.sh asks the same, before it fetches the package.
	[[nodiscard]] bool               Asks() const { return m_step == Step::Ask; }
	[[nodiscard]] const std::string& Question() const { return m_question; }
	[[nodiscard]] const std::string& Yes() const { return m_yes; } // the button
	void                             Answer(bool yes);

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
	InstallAnswer                 m_before;
	std::string                   m_question;
	std::string                   m_yes;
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
