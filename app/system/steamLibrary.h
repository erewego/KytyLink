#ifndef KYTYLINK_APP_SYSTEM_STEAMLIBRARY_H_
#define KYTYLINK_APP_SYSTEM_STEAMLIBRARY_H_

#include "app/ui/data.h"
#include "transport/error.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace KytyLink {

// What this device has of Steam, and how Steam is to start this app: one file for each system (steamWindows.cpp and so on).
struct SteamHere {
	std::filesystem::path folder;  // Steam's own, with userdata in it. Empty: there is none
	std::filesystem::path program; // empty: the one that runs will not be there the next time
	std::string           options;

	bool                  from_it = false; // Steam has started this app
	bool (*runs)()                = nullptr;
	// For a Steam that nobody can close, because it is what the headset shows: gives this app to it as it runs. Null: it can be closed.
	bool (*ask)(const SteamHere& here, Error& error) = nullptr;
	std::filesystem::path marker;                         // for `ask`: the file that Steam wants to see beside it,
	std::filesystem::path own;                            // and our folder
	// The same Steam, when it has an entry already that starts `old`, another copy of this app: nobody can change it, and asked again Steam would make a second one. So a link at `old` leads here
	// from then on, and what was there lies beside it. Only where the folder of `old` is still there. Null: there is no such way.
	bool (*lead)(const std::string& old, const SteamHere& here, Error& error) = nullptr;
	// Where this app is to be started by Steam (throughSteam.h): asks it to start the entry that it calls `game`, and says whether an app runs that it has started so. Null: it does not matter.
	bool (*start)(uint64_t game, Error& error) = nullptr;
	bool (*started)(uint64_t game)             = nullptr;
	bool                  desktop              = false; // it was started in a desktop that lies within Steam's screen
	std::filesystem::path asked;                        // a file that is there while a start waits for Steam. Empty: not remembered
};

// `instead`: a folder in place of the player's Steam, for a test. Nothing counts as running there.
SteamHere FindSteam(const std::filesystem::path& instead);

#ifndef _WIN32
// The `ask` and the `lead` of a Steam Frame.
bool AskSteam(const SteamHere& here, Error& error);
bool LeadOn(const std::string& old, const SteamHere& here, Error& error);
void LeadNoMore(const std::filesystem::path& old, const std::filesystem::path& program); // what was there before is back
// An entry for the system's menu. `options`: with a blank before them.
std::string MenuEntry(const std::string& name, const std::filesystem::path& program, const std::string& options, const std::filesystem::path& icon);
#endif

// It is there, no link, and this user's.
bool IsOwnFolder(const std::filesystem::path& path);
bool IsOwnFile(const std::filesystem::path& path);

// This app in the player's Steam library. It reads when it is made, and writes nothing before Add.
//
// Steam reads its list when it starts and writes it anew when it ends: what is put in meanwhile is lost. So the entry is made while Steam is not there. If it is there, that waits
// until it has ended, as long as the app runs.
class SteamLibrary {
public:
	virtual ~SteamLibrary() = default;

	virtual void Add()                   = 0; // the player wants it: a new entry with its pictures, or the old one brought up to where the app is now
	virtual void Follow(uint64_t now_us) = 0;
	virtual void AddPictures()           = 0; // those that an entry which is there does not have

	[[nodiscard]] const std::string& Starts() const { return m_starts; } // the path of what its entry starts; empty: there is none
	[[nodiscard]] uint32_t   Number() const { return m_number; } // Steam's for that entry; 0: it has none yet
	[[nodiscard]] bool       PicturesWait() const { return m_pictures_wait; } // pictures were written while Steam runs. It looks at new ones only when it starts
	[[nodiscard]] SteamEntry Entry() const { return m_entry; }
	[[nodiscard]] SteamStep  Step() const { return m_step; }
	// What has happened, for the log, without names and places; empty: nothing new.
	std::string TakeNews() { return std::exchange(m_news, {}); }

protected:
	SteamEntry  m_entry = SteamEntry::NoSteam;
	SteamStep   m_step  = SteamStep::None;
	std::string m_news;
	std::string m_starts;
	uint32_t    m_number        = 0;
	bool        m_pictures_wait = false;
};

// Null: this system has no such library.
std::unique_ptr<SteamLibrary> MakeSteamLibrary(const SteamHere& here);

} // namespace KytyLink

#endif // KYTYLINK_APP_SYSTEM_STEAMLIBRARY_H_
