#ifndef KYTYLINK_APP_PADS_DUALSENSE_H_
#define KYTYLINK_APP_PADS_DUALSENSE_H_

#include "app/pads/motors.h"
#include "protocol/pads.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// The bytes of a DualSense, as far as SDL has no call for them: what SDL_SendGamepadEffect takes for it, and what it says about its headphones. Their
// places are the ones that SDL (Zlib) has in SDL_hidapi_ps5.c; those of its sound are known from people who measured them.
namespace KytyLink {

bool IsDualSense(uint16_t maker, uint16_t product); // or the Edge

inline constexpr size_t DUALSENSE_EFFECT = 47;

// Where the pad plays what comes to it as a sound by the cable. It never changes that by itself.
enum class PadSoundTo : uint8_t { AsItIs, Speaker, Headphones };

struct DualSenseWish {
	Motors                                      motors;
	std::array<PadEffects::TriggerEffect, 2>    triggers      = {}; // left, right
	std::optional<std::array<uint8_t, 3>>       light         = {}; // none: as the player has it, and so below
	std::optional<uint8_t>                      player_lights = {};
	std::optional<MuteLight>                    mute_light    = {};
	PadSoundTo                                  sound         = PadSoundTo::AsItIs;

	bool operator==(const DualSenseWish&) const = default;
};

// Makes the reports that bring a pad from what it does to what is wanted. Each says only what changes, and whether the motors turn: a report without that
// would stop them.
class DualSenseEffects {
public:
	// Motors and lights are said again so often while they are wanted: over the air one can be lost, and SDL sets the lights itself some seconds after a
	// pad came by Bluetooth. A trigger's effect is not: it would begin anew.
	static constexpr uint64_t AGAIN_US = 1000000;

	// `new_motors`: its firmware is 2.24 or later, or it is an Edge. `player`: SDL's number for it, for the lights it has by itself.
	DualSenseEffects(bool new_motors, int player): m_new_motors(new_motors), m_player(player) {}

	// To be called until it says no: then there is nothing to send.
	bool Next(uint64_t now_us, const DualSenseWish& wish, std::array<uint8_t, DUALSENSE_EFFECT>& report);

private:
	bool          m_new_motors;
	int           m_player;
	DualSenseWish m_does;
	bool          m_ready   = false; // to turn its motors, and not to play the waveform
	uint64_t      m_said_at = 0;
};

// What SDL gives a pad's light bar and its player lights by itself.
std::array<uint8_t, 3> PlayerColour(int player);
uint8_t                PlayerLights(int player);

// From a report that came from it by the cable. None: it is another one.
std::optional<bool> HasHeadphones(std::span<const uint8_t> report);

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_DUALSENSE_H_
