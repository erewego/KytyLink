#ifndef KYTYLINK_APP_WINDOW_OPTIONS_H_
#define KYTYLINK_APP_WINDOW_OPTIONS_H_

#include "session/pacer.h"
#include "transport/address.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace KytyLink {

struct SteamHere;

enum class Face : uint8_t {
	Automatic, // a window, and the headset for as long as a title is played that is for one
	Window,
	Headset
};

// What the program is started for.
enum class Task : uint8_t { Play, Install, Remove, SelfCheck };

struct Options {
	Task                  task  = Task::Play;
	bool                  yes   = false; // --install: the player has said so already
	bool                  older = false; // and also that an older version is to be in a newer one's place
	bool                  files = false; // --install: InstallPlaces::files_only
	std::string           connect; // empty: the player types it on the page
	std::filesystem::path secret;  // empty: by pairing
	std::filesystem::path keys;    // the folder for what is kept of that; empty: the user's own for this program
	std::string           asks_at; // empty: hosts are looked for in the whole network, or not at all when it is hidden
	std::filesystem::path log;
	std::filesystem::path trace;
	std::filesystem::path fkat;
	std::filesystem::path report; // the folder for it; empty: the app's own, or none if hidden
	std::filesystem::path steam;  // a folder in place of the player's Steam; empty: that one, or none if hidden
	Face                  face           = Face::Automatic;
	std::optional<bool>   fullscreen; // none: as the player has set it
	bool                  hidden         = false;
	bool                  picture_test   = false; // in a headset: ScreenWish::picture_test
	uint32_t              width          = 1280; // of the window
	uint32_t              height         = 720;
	uint32_t              picture_width  = 0; // of the title; 0: automatic
	uint32_t              picture_height = 0;
	std::optional<bool>   full_colour; // none: as the player has set it
	std::optional<Pacing> pacing; // the same
	bool                  grip_haptics    = false; // PadSettings::grips
	bool                  plain_vibration = false; // not that, whatever grip_haptics says
	bool                  mark_video      = false; // AppSession::MarksVideo
	bool                  stereo          = false; // the title's sound comes in two channels, however many loudspeakers there are
	uint32_t              seconds        = 0; // 0: until it is closed
	bool                  plain          = false; // as the menu's entry starts it: nothing, or only --fullscreen
	// No option, but what was tried before (app/system/throughSteam.h).
	std::shared_ptr<const SteamHere> has_steam;   // what is known of Steam since then; null: it was not asked
	std::filesystem::path steamvr;                // a folder in place of SteamVR's; empty: that one, or none if hidden
	std::string           not_by_steam;           // why Steam was not asked to start it, or in vain; for the log
	std::string           in_memory;              // what is said of it in the report (app/system/programInMemory.h)
	bool                  no_controllers = false; // and the player has to know, because the headset's controllers do nothing
};

extern const char USAGE[];

// `args` without the program's name, UTF-8. False: something in it is not understood.
bool ReadOptions(int count, const char* const* args, Options& options);

// As ReadAddress, and also without a port: then it is DEFAULT_PORT.
bool ReadHost(const std::string& text, Address& address);

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_OPTIONS_H_
