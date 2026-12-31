#ifndef KYTYLINK_APP_PARTS_H_
#define KYTYLINK_APP_PARTS_H_

#include "app/padsLink.h"
#include "app/playerFeed.h"
#include "app/ui/data.h"
#include "transport/error.h"

struct ImDrawData;
struct SDL_Window;

// What the window's loop sees of the parts that show, play and hold the pads. It makes the window, asks SDL for video, sound and gamepads before any
// Begin, and is the only one that takes SDL's events. It calls Begin and End, and all else unless something else is said, from its own thread, the
// program's first. Whoever is given a feed or a link uses it until End returns.
namespace KytyLink {

// The title's picture, the emulator's menu over it, and the pages over both. Has the graphics card to itself.
class Screen {
public:
	virtual ~Screen() = default;

	// False: it cannot be, and `error` says why. The window has to be one for Vulkan. Without one (null) it draws into memory, for tests.
	virtual bool Begin(SDL_Window* window, PlayerFeed& feed, Error& error) = 0;
	virtual void End()                                                    = 0;
	// What the screen that the window is on can show, for Session::Connect. Changes when the window goes to another one.
	virtual PlayerCan Can() = 0;
	// One refresh, and waits for it, so that the loop has the screen's pace. `title`: whether the picture and the menu are shown, or black. `pages`: what
	// Pages::Frame returned, or null; after it ImGui's textures are as the renderer has to leave them. False: the graphics card is lost for good.
	virtual bool Draw(bool title, ImDrawData* pages, Error& error) = 0;
};

// Plays the title's sound, in a thread that SDL makes for it.
class SoundOut {
public:
	virtual ~SoundOut() = default;

	virtual bool Begin(PlayerFeed& feed, Error& error) = 0;
	virtual void End()                                 = 0;
	virtual void Silent(bool silent)                   = 0; // it goes on unheard: SoundAt::Tv, Settings::mute_behind
};

struct PadSettings {
	Controllers controllers = Controllers::Direct;
	bool        microphone  = false; // the title may listen
	bool        grips       = false; // a title's fine haptics on a Steam Controller's grips. Not by itself: nobody has tried it with a real one yet. Else it vibrates simply
	bool        swaps       = false; // Settings::swaps_buttons
	bool        one_trackpad = false; // Settings::one_trackpad
	GyroAim     gyro         = GyroAim::Yaw; // Settings::gyro
	uint32_t    click        = 0;     // Settings::click; 0: none
	bool        in_headset  = false; // the headset's own controllers are read elsewhere: a pad that Steam makes of them is not to come as well

	bool operator==(const PadSettings&) const = default;
};

// Opens every pad there is and has a thread of its own, since the window's stands still while the window is moved. The pages get the pads' events from SDL.
class Pads {
public:
	virtual ~Pads() = default;

	virtual bool Begin(PadsLink& link, Error& error) = 0;
	virtual void End()                               = 0; // no pad shakes or shines after it
	virtual void Set(const PadSettings& settings)    = 0;
	// False: the pages have them, or the window is not in front. For the title nothing is held then, and nothing shakes; a button that is held when it
	// becomes true again counts from its next press on. `keys`: the same for keyboard and mouse, which are never the title's behind another window.
	virtual void ToTitle(bool pads, bool keys) = 0;
	void         ToTitle(bool all) { ToTitle(all, all); }
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PARTS_H_
