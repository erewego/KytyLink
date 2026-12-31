#ifndef KYTYLINK_APP_PADS_GAMEPAD_H_
#define KYTYLINK_APP_PADS_GAMEPAD_H_

#include "app/pads/dualSense.h"
#include "app/pads/gyroAim.h"
#include "app/pads/motionWatch.h"
#include "app/pads/motors.h"
#include "app/pads/padForTitle.h"
#include "app/pads/padNumbers.h"
#include "app/pads/whichPads.h"
#include "app/ui/data.h"
#include "protocol/pads.h"
#include "protocol/meanTurning.h"

#include <SDL3/SDL_gamepad.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace KytyLink {

struct PadEvent;

// One pad that SDL has opened. The pads' thread, and no other.
class Gamepad {
public:
	static std::unique_ptr<Gamepad> Open(SDL_JoystickID id); // null: it is gone already, or SDL cannot
	~Gamepad();
	Gamepad(const Gamepad&)            = delete;
	Gamepad& operator=(const Gamepad&) = delete;

	[[nodiscard]] SDL_JoystickID Id() const { return m_id; }
	[[nodiscard]] bool           IsThere() const { return SDL_GamepadConnected(m_pad); }
	[[nodiscard]] PadSeen        Seen() const;
	[[nodiscard]] PadIdentity    Identity() const;
	[[nodiscard]] const char*    Path() const; // the system's, never null
	// A DualSense that SDL talks to itself; its sound devices are looked for when it is on a cable.
	[[nodiscard]] bool IsDualSense() const { return m_dualsense.has_value(); }
	[[nodiscard]] bool IsWireless() const { return SDL_GetGamepadConnectionState(m_pad) == SDL_JOYSTICK_CONNECTION_WIRELESS; }

	// All it can but for what a sound device does for it.
	// `playing`: a title has it now, and what is said of its motion sensor stays: a host takes a pad that can do something else for another one, and for a title that is a pad pulled out.
	[[nodiscard]] PadDescription Describe(uint8_t number, bool playing);

	void ListenToMotion(bool listen); // costs a wireless pad some of its battery
	// PadSettings::swaps. After a change LookAtAll is due: what is held has another name now.
	void Swap(bool is) { m_swaps = is; }
	// To be called often. Its sensor is switched on for a title when somebody has switched it off, if it can be (MotionWatch), and off again after it.
	void               FollowMotion(uint64_t now_us, MotionWatch::Need need, MotionSwitch& by, PadForTitle& to);
	[[nodiscard]] bool HasSilentMotion() const { return m_motion_watch.IsSilent(); }
	[[nodiscard]] bool HasMotionSwitchedOn() const { return m_motion_watch.WasSwitchedOn(); }
	void Take(const PadEvent& event, PadForTitle& to);
	// Two trackpads, one for each thumb: a Steam Deck's, and those of Valve's own controllers.
	[[nodiscard]] bool HasTrackpads() const { return m_surfaces == 2 && Seen().maker == VALVE; }
	// The controller that is part of a Steam Deck, without Steam between: it is held as a screen is.
	[[nodiscard]] bool IsDeck() const { return m_deck; }
	[[nodiscard]] std::optional<int> HeldAt() const { return HeldDegrees(m_up.Up()); } // of a Deck
	// PadSettings::gyro. Nothing for other pads.
	void GyroIs(GyroAim is) { m_gyro = is; }
	// PadSettings::one_trackpad. What is held on them is let go of when that changes.
	void OneTrackpad(bool is, PadForTitle& to);
	struct Click {
		bool right = false;
		bool down  = false;
	};
	[[nodiscard]] std::optional<Click> ClickOf(const PadEvent& event) const; // of a trackpad, when it is one for the title
	// Where sticks and triggers are now.
	void Look(PadForTitle& to);
	// A button is down or a trigger pulled, and with `steers` also: the left stick points somewhere. What only feels a finger is no button.
	[[nodiscard]] bool IsPressed(bool steers) const;
	// Buttons and fingers as they are now: only when events were lost, because this can be ahead of those that are still to be taken.
	void                                           LookAtAll(PadForTitle& to);
	void                                           LookAtButtons(PadForTitle& to);
	[[nodiscard]] std::optional<PadState::Battery> Battery() const;

	// To be called often, also with nothing new. `waveform`: it plays that itself, so strength and frequency are not made into motors.
	void Do(uint64_t now_us, const PadEffects& effects, bool waveform, PadSoundTo sound);

private:
	[[nodiscard]] PadButton Meant(PadButton b) const { return m_swaps ? Swapped(b) : b; }

	static constexpr uint32_t TURN_MS  = 1000; // SDL ends it then by itself, should this thread not be able to
	static constexpr uint64_t AGAIN_US = 400000;

	Gamepad(SDL_Gamepad* pad, SDL_JoystickID id);
	[[nodiscard]] SensorValues AsAimed(const SensorValues& gyro) const; // a Deck's, by m_gyro
	void Moved(const std::array<float, 3>& values, PadForTitle& to);

	SDL_Gamepad*                          m_pad;
	SDL_JoystickID                        m_id;
	bool                                  m_swaps    = false;
	bool                                  m_listens  = false;
	MotionWatch                           m_motion_watch;
	bool                                  m_tells_motion = true;
	int                                   m_surfaces = 0; // touchpads
	bool                                  m_one_trackpad = false;
	bool                                  m_deck         = false; // IsDeck
	GyroAim                               m_gyro         = GyroAim::Yaw;
	WhereUpIs                             m_up; // of a Deck, whatever is set: so it is known at once, and for the report
	std::array<bool, 2>                   m_clicked  = {}; // of two of them
	PadState::Motion                      m_motion;
	MeanTurning                           m_turned; // since the last Look: when that was late there are several samples
	std::optional<DualSenseEffects>       m_dualsense; // it takes its reports
	Motors                                m_turns;
	uint64_t                              m_turned_at = 0;
	std::optional<std::array<uint8_t, 3>> m_light;
};

// What SDL says about it as the protocol has it. None: it has no battery, or does not tell.
std::optional<PadState::Battery> BatteryOf(SDL_PowerState state, int percent);

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_GAMEPAD_H_
