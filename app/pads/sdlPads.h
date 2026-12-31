#ifndef KYTYLINK_APP_PADS_SDLPADS_H_
#define KYTYLINK_APP_PADS_SDLPADS_H_

#include "app/pads/clickTicks.h"
#include "app/pads/fingerMouse.h"
#include "app/pads/gamepad.h"
#include "app/pads/gripSounds.h"
#include "app/pads/keyboardPad.h"
#include "app/pads/padEvents.h"
#include "app/pads/padForTitle.h"
#include "app/pads/padNumbers.h"
#include "app/pads/padSounds.h"
#include "app/pads/screenFingers.h"
#include "app/pads/soundPlaces.h"
#include "app/pads/steamPads.h"
#include "app/pads/whichPads.h"
#include "app/parts.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

struct SDL_Thread;

namespace KytyLink {

// What the pages may say about it.
struct PadsNow {
	uint32_t pads        = 0;     // without the keyboard
	bool     other_way   = false; // one of them is not there in the way that was chosen, and is used in the other one
	bool     needs_cable = false; // a DualSense is there by Bluetooth: without waveform, speaker and microphone
	bool     steam_pad   = false; // one of Valve's own controllers is used directly
	bool     deck        = false; // one is part of a Steam Deck, and its motion comes from itself
	bool     trackpads   = false; // one has two trackpads (Gamepad::HasTrackpads),
	bool     clicks      = false; // and is one that this app makes click (ClickTicks)
	uint32_t grips       = 0;     // Steam Controllers that feel a title's haptics as they are
	GripFault no_grips   = GripFault::None; // one of them does not, though it should
	bool     cured       = false; // one was left switched on, and is off now (GripMark)
	bool     moves       = false; // the motion sensor of one was off, and is switched on for the title (MotionWatch)
	bool     no_motion   = false; // nothing comes from the motion sensor of one, and the next title is told of none
	bool     no_right    = false; // one of them is there and the system does not let this user open it (MayNotOpenSteamPad), and none is used
	bool     keyboard    = false; // keyboard and mouse are a pad now: the window should hold the mouse while the title is shown

	bool operator==(const PadsNow&) const = default;
};

// All pads that SDL sees, each as one of the protocol's, and keyboard and mouse as one more while there is none of them.
class SdlPads final: public Pads {
public:
	// Before SDL is asked for gamepads: Steam tells it to leave out the pads that it handles itself, and then "Direct" would find none.
	static void BeforeSdl();

	SdlPads(): SdlPads(m_system_places) {}
	explicit SdlPads(SoundPlaces& places): SdlPads(places, std::make_shared<SystemGripPorts>()) {} // for a test, as the next one
	SdlPads(SoundPlaces& places, std::shared_ptr<GripPorts> ports): m_sounds(places), m_grips(ports, m_mark), m_clicks(std::move(ports)) {}
	~SdlPads() override { End(); }

	bool Begin(PadsLink& link, Error& error) override;
	void End() override;
	void Set(const PadSettings& settings) override;
	using Pads::ToTitle;
	void ToTitle(bool pads, bool keys) override {
		m_to_title      = pads;
		m_keys_to_title = keys;
	}
	// Before Begin: no pad is opened but those that a test has made up.
	void               OnlyVirtual() { m_only_virtual = true; }
	[[nodiscard]] bool IsOnlyVirtual() const { return m_only_virtual; }
	// Before Begin: Steam has started this app, and its pads are for it (Nameless).
	void FromSteam(bool is) { m_from_steam = is; }
	// Before Begin: the system makes a mouse of the fingers on the screen (FingerMouse).
	void FingersAsMouse(bool may) { m_finger_mouse.Begin(may); }
	// Any time: the window's width and height in its mouse's measure, and where the title's picture is in it, for fingers on it. No picture: they are nothing to the title.
	struct Window {
		float                  width  = 0;
		float                  height = 0;
		ScreenFingers::Picture picture;

		bool operator==(const Window&) const = default;
	};
	void Shows(const Window& window);
	// Before Begin: the file for GripMark.
	void KeepGripMark(const std::filesystem::path& file) { m_mark->Open(file); }
	// Before Begin, for a test: how a pad's motion sensor is switched.
	void SwitchMotionBy(std::shared_ptr<MotionSwitch> by) { m_motion_switch = std::move(by); }
	// Before Begin, for a test: MayNotOpenSteamPad's folders, so that nothing depends on what is plugged into the machine.
	void HidFolders(const std::filesystem::path& listed, const std::filesystem::path& devices) {
		m_listed  = listed;
		m_devices = devices;
	}

	// Before Begin: a number that none of these pads gets, for somebody else's. `perhaps`: who may never come, so the pads get the numbers that they would have without him.
	uint8_t Reserve(bool perhaps = false) {
		static constexpr PadIdentity WHO {"headset"};
		return perhaps ? m_numbers.TakeLast(WHO) : m_numbers.Take(WHO);
	}

	// True: the player wants the app's own panel. Share pressed while L1 and R1 are held, or Escape (PadForTitle says why). Each once, any thread.
	bool                  TakePanelChord() { return m_chord.exchange(false); }
	[[nodiscard]] PadsNow Now();
	// At what angle a Steam Deck is held (HeldDegrees), for the report. None: there is none, or it does not know.
	[[nodiscard]] std::optional<int> HeldAt() const {
		const int at = m_held_at;
		return at == NOT_HELD ? std::nullopt : std::optional(at);
	}

private:
	static constexpr int      NOT_HELD = 1000;
	static constexpr uint64_t LOOK_US = 100000; // for pads that came or went, what they can and how full they are
	static constexpr uint64_t TICK_US = 1000;
	static constexpr uint64_t RIGHTS_US = 2000000; // for a controller that may not be opened, while the title does not have the pads
	static constexpr uint64_t QUIET_US = 100000; // after the last press on a pad: what Steam makes of it comes a little later, and a short press is over by then
	static constexpr uint64_t REST_US = 8000;   // without a connection: only the pages want them

	struct Seat {
		std::unique_ptr<Gamepad>      pad; // null: free, or the keyboard's
		PadForTitle                   title;
		PadDescription                is;   // but for what its sound devices do
		std::optional<PadDescription> told; // none: the host does not know it
		std::optional<PadState>       sent;
		PadEffects                    effects;
	};
	struct Known {
		SDL_JoystickID id = 0; // 0: free
		PadSeen        what;
	};

	static int Run(void* self);
	void       Work();
	void       Tick(uint64_t now_us);
	void       Look(uint64_t now_us);
	void       Hear(std::span<const PadEvent> events);
	void       HearMouse(const PadEvent& e);
	void       HearFinger(ScreenFingers::Phase phase, uint32_t finger, float x, float y);
	void       FollowConnection();
	void       Serve(uint8_t number, uint64_t now_us);
	void       ServeKeyboard(uint64_t now_us);
	void       Tell(uint8_t number, const PadDescription& what, const PadState& state);
	void       Sit(std::unique_ptr<Gamepad> pad);
	void       Leave(uint8_t number);
	bool       IsPressed() const; // any of them
	void       LeaveKeyboard();
	Seat*      Find(SDL_JoystickID id);
	void       Say(PadWay chosen);

	SystemSoundPlaces m_system_places; // (first: m_sounds ends before it)
	PadSounds         m_sounds;
	const std::shared_ptr<GripMark> m_mark = std::make_shared<GripMark>(); // (before m_grips)
	GripSounds        m_grips; // the pads' thread's, as the next one
	ClickTicks        m_clicks;
	PadEvents         m_events;
	std::atomic<int>              m_held_at = NOT_HELD;
	std::shared_ptr<MotionSwitch> m_motion_switch = std::make_shared<SystemMotionSwitch>();
	bool              m_only_virtual = false;
	bool              m_from_steam   = false;
	std::filesystem::path m_listed   = HID_LISTED;
	std::filesystem::path m_devices  = HID_DEVICES;
	SDL_Thread*       m_thread = nullptr;
	PadsLink*         m_link   = nullptr;

	std::atomic<bool> m_end      = false;
	std::atomic<bool> m_to_title = false;
	std::atomic<bool> m_keys_to_title = false;
	std::atomic<bool> m_chord    = false;
	std::mutex        m_mutex; // for these three
	PadSettings       m_wanted;
	Window            m_window_wanted;
	PadsNow           m_now;

	// The thread's own.
	PadSettings                 m_settings;
	bool                        m_shows      = false; // m_to_title in this tick,
	bool                        m_keys_show  = false; // and m_keys_to_title
	uint32_t                    m_connection = 0;
	uint64_t                    m_look_at    = 0;
	uint64_t                    m_rights_at  = 0;
	bool                        m_no_right   = false;
	bool                        m_waits      = false; // the pads are to be used in the other way, as soon as nothing is pressed on them
	uint64_t                    m_pressed_at = 0;     // when a button of any of them went down or up, or was down while that waits
	PadNumbers                  m_numbers;
	std::array<Seat, MAX_PADS>  m_seats;
	std::array<Known, 64>       m_known;
	KeyboardPad                 m_keyboard;
	std::optional<uint8_t>      m_keyboard_number;
	Window                      m_window;
	FingerMouse                 m_finger_mouse;
	ScreenFingers               m_fingers;
	uint8_t                     m_fingers_on   = 0;     // the pad that has them, and
	uint8_t                     m_pressed_last = 0;     // that a button was pressed on last: it is in the player's hands
	bool                        m_screen_used  = false; // a finger was on the screen, so it is one for fingers
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_SDLPADS_H_
