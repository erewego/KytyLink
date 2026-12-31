#ifndef KYTYLINK_PROTOCOL_PADS_H_
#define KYTYLINK_PROTOCOL_PADS_H_

#include "protocol/control.h"
#include "protocol/state.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// The app's pads. Each has a number under MAX_PADS. The app describes it over the connection that keeps order, sends its state on the
// input channel again and again, and gets its effects on the effects channel, both with PadKind(number) as the datagram's kind
// (SendState, StateReceiver). A state of a pad that was not described yet is thrown away. A number that became free is given to another
// pad as late as possible, so that no state of the old one is still on its way.
//
// Presses are counted from 0 on when a pad is described: by the app in a new PadState for each pad, by the host in a PadInput. So one that
// came before the first state that arrives is not lost.
namespace KytyLink {

inline constexpr uint8_t MAX_PADS = 16;

constexpr uint8_t PadKind(uint8_t pad) {
	return static_cast<uint8_t>(pad + 1);
}

enum PadCan : uint32_t {
	PAD_TOUCHPAD        = 1u << 0u,
	PAD_GYRO            = 1u << 1u, // and acceleration
	PAD_TRIGGER_EFFECTS = 1u << 2u,
	PAD_HAPTICS         = 1u << 3u, // a strength and a frequency for each side
	PAD_LIGHT_BAR       = 1u << 4u,
	PAD_BATTERY         = 1u << 5u,
	PAD_MOTORS          = 1u << 6u,
	PAD_WAVEFORM        = 1u << 7u, // plays haptics as a sound of two channels (padSound.h); without it, it gets strength and frequency
	PAD_SPEAKER         = 1u << 8u,
	PAD_HEADPHONES      = 1u << 9u, // some are plugged in: what is for the speaker is heard there
	PAD_PLAYER_LIGHTS   = 1u << 10u,
	PAD_MUTE_LIGHT      = 1u << 11u,
	PAD_MICROPHONE      = 1u << 12u // it has one, and the player allows it
};

// How the app gets at the pad. One of a later build is handed on.
enum class PadWay : uint16_t {
	Unknown    = 0,
	Direct     = 1,
	SteamInput = 2 // the player's Steam layout is in it; what it cannot do that way is not in `can`
};

// The parts of a headset's controllers that can feel a finger which only rests on them, a bit each. A, B, X and Y are PadButton's South, East, West and North.
enum HandPart : uint32_t {
	PART_TRIGGER    = 1u << 0u,
	PART_GRIP       = 1u << 1u,
	PART_BUMPER     = 1u << 2u,
	PART_STICK      = 1u << 3u,
	PART_A          = 1u << 4u,
	PART_B          = 1u << 5u,
	PART_X          = 1u << 6u,
	PART_Y          = 1u << 7u,
	PART_UP         = 1u << 8u,
	PART_DOWN       = 1u << 9u,
	PART_LEFT       = 1u << 10u,
	PART_RIGHT      = 1u << 11u,
	PART_MENU       = 1u << 12u,
	PART_VIEW       = 1u << 13u,
	PART_THUMB_REST = 1u << 14u,
	PART_TRACKPAD   = 1u << 15u
};

// What the grip of a headset's controller tells. One of a later build is handed on.
enum class GripKind : uint8_t {
	Unknown   = 0, // or there is none
	Click     = 1, // pressed or not
	Value     = 2, // how far it is pulled
	TwoStages = 3  // that, and whether it is pressed on beyond it
};

// What a pad is: the emulator chooses button pictures, mapping and sound by it, so nothing is decided in the app. Sent when it is plugged
// in, and again when something about it changes. `can` is what it really can do now, over this connection and with what the player allows.
struct PadDescription {
	uint8_t              pad     = 0;
	uint16_t             maker   = 0; // USB numbers; 0: it has none
	uint16_t             product = 0;
	uint16_t             type    = 0; // SDL_GamepadType
	uint32_t             can     = 0; // PadCan
	std::array<char, 64> name    = {}; // UTF-8 up to a zero
	std::array<char, 96> profile = {}; // a headset's controller has no USB numbers: its OpenXR interaction profile
	PadWay               way     = PadWay::Unknown;
	// Of a headset's controllers, left and right. All 0: an app that does not say it.
	std::array<uint32_t, 2> hand_buttons = {}; // that each has, a bit for each PadButton. A shoulder that is held and not among them is the grip, which stands in for it
	std::array<uint32_t, 2> hand_feels   = {}; // HandPart
	std::array<GripKind, 2> hand_grips   = {};

	bool operator==(const PadDescription&) const = default;
};

size_t WritePadDescription(const PadDescription& pad, std::span<uint8_t> out);
bool   ReadPadDescription(std::span<const uint8_t> message, PadDescription& pad);
size_t WritePadGone(uint8_t pad, std::span<uint8_t> out);
bool   ReadPadGone(std::span<const uint8_t> message, uint8_t& pad);

// Numbered as SDL_GamepadButton is; those up to 31 that SDL does not use yet are carried too.
enum class PadButton : uint8_t {
	South = 0, East, West, North, Back, Guide, Start, LeftStick, RightStick, LeftShoulder, RightShoulder, Up, Down, Left, Right,
	Misc1, RightPaddle1, LeftPaddle1, RightPaddle2, LeftPaddle2, Touchpad, Misc2, Misc3, Misc4, Misc5, Misc6
};
inline constexpr size_t PAD_BUTTONS = 32;

// All that matters about a pad now. Sticks and triggers as SDL has them: to the right and down is positive, a trigger goes from 0 to 32767.
struct PadState {
	struct Touch {
		bool     down  = false;
		uint8_t  count = 0; // of touches, as `presses`
		uint16_t x     = 0; // 65535: right
		uint16_t y     = 0; // 65535: bottom

		bool operator==(const Touch&) const = default;
	};
	struct Motion {
		uint32_t             at_us        = 0;  // the pad's or the app's clock, for the time between two
		std::array<float, 3> gyro         = {}; // radians a second, about x, y and z as SDL has them
		std::array<float, 3> acceleration = {}; // m/s^2, gravity included

		bool operator==(const Motion&) const = default;
	};
	struct Battery {
		uint8_t percent  = 0;
		bool    charging = false;

		bool operator==(const Battery&) const = default;
	};

	uint32_t                         held     = 0;  // a bit for each button
	std::array<uint8_t, PAD_BUTTONS> presses  = {}; // how often each was pressed so far; after 255 comes 0
	std::array<int16_t, 4>           sticks   = {}; // left x and y, right x and y
	std::array<uint16_t, 2>          triggers = {}; // left, right
	std::array<uint16_t, 2>          grips    = {}; // of a headset's controllers, as triggers
	std::array<Touch, 2>             touches  = {};
	std::optional<Motion>            motion   = {};
	std::optional<Battery>           battery  = {};
	// Of a headset's controllers, left and right.
	std::array<uint32_t, 2>               felt          = {}; // parts with a finger on them, HandPart. Nothing is pressed by that
	std::optional<std::array<uint8_t, 4>> nearness      = {}; // how near a finger is: left and right trigger, left and right grip, 255: on it; none: they do not tell
	std::array<uint16_t, 2>               second_stages = {}; // of the grips, as triggers

	bool operator==(const PadState&) const = default;

	[[nodiscard]] bool IsHeld(PadButton b) const { return (held >> static_cast<uint32_t>(b) & 1u) != 0; }
	// Keeps `held` and `presses` together. For the app, on one PadState that lives as long as the pad.
	void Set(PadButton b, bool down);
	void SetTouch(size_t finger, bool down, uint16_t x, uint16_t y);
};

// How often a button was pressed between two states that arrived, also when it is up in both: a short press, or a lost datagram.
uint8_t PressesBetween(const PadState& before, const PadState& now, PadButton b);

// The host's end of one pad.
class PadInput {
public:
	explicit PadInput(uint8_t pad): m_states(Channel::Input, PadKind(pad)) {}

	// With each description, and when it is gone. A description of a pad that is there already changes nothing here.
	void Described();
	void Gone() { m_there = false; }

	// True: it is a newer state of this pad. False also while the pad is not described.
	bool                          Receive(uint64_t now_us, const Opened& message);
	[[nodiscard]] const PadState& State() const { return m_now; }
	// Since the state before the newest one, or since the pad was described.
	[[nodiscard]] uint8_t  Pressed(PadButton b) const { return PressesBetween(m_before, m_now, b); }
	[[nodiscard]] uint8_t  Touched(size_t finger) const;
	[[nodiscard]] uint64_t Age(uint64_t now_us) const { return m_states.Age(now_us); }
	[[nodiscard]] uint32_t HeardUs() const { return m_heard_us; } // WritePadState's, of State()
	// So far the pad has turned around each of its axes, in radians, by all the states that came: State() is only the newest, and whoever looks when two have come sees nothing of the one before it.
	[[nodiscard]] const std::array<double, 3>& Turned() const { return m_turned; }

private:
	StateReceiver m_states;
	bool          m_there    = false;
	uint32_t      m_heard_us = 0;
	PadState      m_before;
	PadState      m_now;

	std::array<double, 3> m_turned = {};
};

inline constexpr size_t  MAX_TRIGGER_EFFECT = 16; // a DualSense has 11
inline constexpr uint8_t MOST_PLAYER_LIGHTS = 31;

enum class MuteLight : uint8_t { Off = 0, On = 1, Breathing = 2 };

// What a pad does from now on until the next one arrives, and nothing any more when none arrives for a while (StateReceiver::Age): so it is
// sent at each change and a few times a second.
struct PadEffects {
	struct Haptic {
		float strength = 0; // 0 to 1
		float hz       = 0; // 0: as the pad likes

		bool operator==(const Haptic&) const = default;
	};
	struct TriggerEffect {
		uint8_t                                 size  = 0; // 0: none
		std::array<uint8_t, MAX_TRIGGER_EFFECT> bytes = {}; // as the pad takes them

		bool operator==(const TriggerEffect&) const = default;
	};

	uint16_t                              low_motor  = 0; // 65535: all it can
	uint16_t                              high_motor = 0;
	std::array<Haptic, 2>                 haptics    = {}; // left, right
	std::array<TriggerEffect, 2>          triggers   = {};
	std::optional<std::array<uint8_t, 3>> light      = {}; // red, green, blue; none: as the player has it
	std::optional<uint8_t>                player_lights = {}; // a bit for each of five, the lowest is the left one; none: as the app has it
	std::optional<MuteLight>              mute_light    = {}; // of the mute button; none: as the app has it

	bool operator==(const PadEffects&) const = default;
};

// Written to the start of `out`; the size, or 0: a number in it cannot be, or it does not fit. Reading refuses the same, and leaves an empty one.
// `heard_us`: the app's clock when it heard of the last press or move of a stick, trigger or finger that is in it; 0: not said.
size_t WritePadState(const PadState& state, std::span<uint8_t> out, uint32_t heard_us = 0);
bool   ReadPadState(std::span<const uint8_t> in, PadState& state, uint32_t* heard_us = nullptr);
// Whether the player did something between the two. How the pad lies in the hand, where fingers rest on it and its battery are not that.
bool   IsMoved(const PadState& before, const PadState& now);
size_t WritePadEffects(const PadEffects& effects, std::span<uint8_t> out);
bool   ReadPadEffects(std::span<const uint8_t> in, PadEffects& effects);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_PADS_H_
