#ifndef KYTYLINK_APP_PLAYER_PLAYER_H_
#define KYTYLINK_APP_PLAYER_PLAYER_H_

#include "app/parts.h"
#include "app/player/loudspeakers.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

namespace KytyLink {
class ReportFile;
}
struct ImGuiContext;
union SDL_Event;

// What this folder makes for the window: parts.h, and what only it can do.
namespace KytyLink {

enum class Showing : uint8_t {
	Newest, // whole pictures, and at each refresh the newest there is
	AtOnce, // also in the middle of a refresh: a little sooner, and the picture may be torn
	InOrder // each for one refresh. What is left where a system has nothing else; the next one is drawn only when the last is on the screen
};

struct ScreenWish {
	Showing  showing       = Showing::Newest;
	uint32_t memory_width  = 1280;  // without a window
	uint32_t memory_height = 720;
	uint32_t memory_rate   = 60000; // refreshes in 1000 s; 0: as fast as it goes
	bool     memory_hdr    = false; // it is one that shows HDR, with this white for SDR in nits
	float    memory_white  = 203;
	bool     copies        = false; // PlayerScreen::Pixels, for tests
	bool     fkat          = false; // the marks in each picture are read, and go to PlayerFeed::SawFkat
	// What the title's HDR picture keeps to: for the screen, as HDR metadata. None: it is told nothing.
	std::optional<ScreenLight> title_light = {};
	bool     hdr           = true;  // the player wants it where the headset has it. A window goes by the picture that comes
	bool     picture_test  = false; // for some seconds a headset shows what it does with fine and with very bright light
	bool     panel         = false; // a title's SDR pictures are read as on its screen, by gamma 2.2, and a VR title's eyes as on the PS VR2's panel. False: as sRGB. Only a headset does it
	bool     always        = false; // the pages alone are drawn at each refresh, also when they are the same as before. For a test
	int      brightness    = 0;     // steps that a VR title's eyes are made brighter here. Only a headset does it, and not for a flat picture
	float    sdr_white     = 203;   // nits of an HDR picture that become white where a headset shows it in SDR
};

struct ScreenFigures {
	const char* card      = "";
	uint32_t    decode_us = 0; // what the graphics card needed for the last picture, and for drawing the last frame. 0: not known
	uint32_t    draw_us   = 0;
	uint64_t    frames    = 0; // drawn
	uint64_t    pictures  = 0; // of the title, shown
	uint64_t    holes     = 0; // of these, with pieces missing
	uint64_t    refused   = 0; // could not be shown
	uint32_t    refused_now = 0;  // of them, those since the last one that was shown,
	const char* refused_why = ""; // and why the last one could not be
	PictureFacts refused_one = {};
	uint32_t    lost      = 0; // how often the graphics card was
	uint64_t    missed    = 0; // refreshes for which nothing was ready in time. Only a headset tells
	uint32_t    rate      = 0; // that the headset really has, in 1000 s, and what its runtime says; 0: not known
	uint32_t    said_rate = 0;
	uint32_t    eyes_width  = 0;   // of the image that each of the title's eyes was drawn into in the headset; 0: none was
	uint32_t    eyes_height = 0;
	bool        hdr       = false; // the title's picture is, and the screen shows it so
	bool        hdr_refused = false; // the headset offered it, and then did not take it
	const char* hdr_why   = "";    // what the screen can do about that, in a few words
	bool        tells     = false; // the driver hands HDR metadata to the screen
	std::optional<ScreenLight> told = {}; // the screen was, of the title's picture
	float       sdr_nits  = 0;     // white of SDR on it; 0: it is no HDR screen
	uint32_t    made      = 0;     // how often the window got new images: another size, colour or screen, or the system wanted it
	uint32_t    width     = 0;     // of them
	uint32_t    height    = 0;
	const char* showing   = "";    // how they get to the screen
	bool        looks     = false; // it is still being found out how this card unpacks best
	uint64_t    same_since = 0;    // the pages alone are in the window and nothing of them has changed since then, NowUs; 0: that is not so. A headset does not say it

	void Refuse(const PictureFacts& picture, const char* why) {
		refused++;
		refused_now++;
		refused_why = why;
		refused_one = picture;
	}
};

class PlayerScreen: public Screen {
public:
	// Any time, also before Begin. In the thread of all else.
	virtual void                        Set(const ScreenWish& wish) = 0;
	[[nodiscard]] virtual ScreenFigures Figures() const             = 0;
	// What was drawn last, red, green, blue and alpha; of an HDR screen's 10 bits the upper 8. False: nothing, or not asked for.
	virtual bool Pixels(std::vector<uint8_t>& rgba, uint32_t& width, uint32_t& height) = 0;
	// The same with all bits, three numbers a pixel. False also: that was no HDR.
	virtual bool HdrPixels(std::vector<uint16_t>& rgb, uint32_t& width, uint32_t& height) = 0;
	// For a test: as if the system said that HDR is on, or off, for the window's screen.
	virtual void PretendHdr(bool on) = 0;
	virtual void PretendLost()                                                         = 0; // for a test: the graphics card, at the next frame
	virtual void PretendNoRoom() {} // the same: for the planes of the next picture of another size or kind
	// There was no room for a picture in full colour; there may be now: another connection, or the player wants it anew.
	virtual void TryFullColourAgain() {}
	// What the window shows may be gone, or the window is another one: the next Draw draws, whatever it is.
	virtual void DrawAnew() {}
	// Before Begin: where it says what it does, and the folder in which it keeps how this graphics card unpacks best (decoderChoice.h). Without: neither.
	virtual void Use(ReportFile* report, const std::filesystem::path& folder) = 0;
	virtual void LookAgain()                                                  = 0; // that is found out anew, with the next frames
};
std::unique_ptr<PlayerScreen> MakeScreen(const ScreenWish& wish = {});

// Once for the pages' context, before their first Frame: ImGui wants to know what its renderer can do. End the screen before the pages.
void ReadyForPages(ImGuiContext& context);

struct SoundFigures {
	uint32_t rate       = 0;
	float    waiting_ms = 0; // in the store, on average: with the sound card's own part this is the sound's delay here
	uint64_t pieces     = 0;
	uint64_t missing    = 0; // never came, and were filled
	uint32_t dry        = 0; // times that the store was empty
	uint32_t cut        = 0; // times that something was left out, because too much was waiting
	float    loud       = 0; // so much of it is heard: 1 is all, 0 with Silent
	uint32_t channels   = 2; // of what comes
};

class PlayerSound: public SoundOut {
public:
	[[nodiscard]] virtual SoundFigures Figures() const = 0; // any thread
	// While the app is put away the device is given back: an open one plays silence, and that takes power. False: it does not come back.
	virtual bool Rest(bool rests) = 0;
	// How many loudspeakers the output has now, as the system says it: 2, 6 or 8. Fewer than 6, or an output that is a pair of headphones and says two: 2. It goes on as another output becomes
	// the usual one. The window's thread, each time round: it also opens the output anew for as many channels as come.
	virtual uint8_t Speakers(uint64_t now_us) = 0;
};
// What the system says of its outputs. For a test: asked in its place.
struct SoundOutputs {
	SoundOutput              (*usual)(int opened_with) = nullptr; // 0: it is closed
	std::vector<SoundOutput> (*others)()               = nullptr; // all but the usual one
};
std::unique_ptr<PlayerSound> MakeSound(SoundOutputs outputs = {});

// Full screen by F11 or Alt and Enter, and on a pad by View (Create, Select) held and the left stick pressed. Escape is the pages'.
class FullscreenKeys {
public:
	// True: it is about that, and nobody else is to get it. `window` is changed.
	bool Take(const SDL_Event& event, SDL_Window* window);

private:
	uint32_t m_holds = 0; // the pad whose View is down; 0: none
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYER_PLAYER_H_
