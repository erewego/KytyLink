#ifndef KYTYLINK_APP_HEADSET_CONTROLLERSNOW_H_
#define KYTYLINK_APP_HEADSET_CONTROLLERSNOW_H_

#include "protocol/pads.h"
#include "protocol/pose.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace KytyLink {

inline constexpr size_t LEFT  = 0;
inline constexpr size_t RIGHT = 1;

// What the headset's two controllers do now, by meaning and not by brand.
struct ControllersNow {
	struct Hand {
		bool                there   = false; // it is switched on, and its buttons are for us
		std::optional<Pose> grip    = {};    // where it is, from the seat; none: not seen
		bool                sure    = false; // and that is measured now: not where it was last, nor where it can be guessed to be
		std::optional<Pose> aim     = {};    // where it points, along -z; none also: the runtime does not tell
		// How it is turned where it points: also while its place is not seen, as with the hands in the lap. None: that is not measured now.
		std::optional<std::array<float, 4>> points  = {};
		std::optional<std::array<float, 3>> turning = {}; // how fast it turns, rad/s about the seat's axes, as the runtime says it. None: it does not
		float               trigger = 0;     // 0 to 1
		float               squeeze = 0;
		float               second  = 0; // the grip's second stage, 0 to 1
		float               stick_x = 0; // -1 to 1, right is positive
		float               stick_y = 0; // up is positive
		uint32_t            has     = 0; // its buttons, a bit for each PadButton. A grip that is held as a shoulder is not one
		uint32_t            feels   = 0; // its parts that tell when a finger rests on them, HandPart
		uint32_t            felt    = 0; // and those that do
		GripKind            grip_is = GripKind::Unknown;
	};

	std::array<Hand, 2>                 hands   = {}; // left, right
	int64_t                             at_ns   = 0;  // the time that all of it is for, by the headset's clock; 0: it has not said any
	bool                                other_seat = false; // all places are seen from somewhere else than the last time
	bool                                asked   = false; // the runtime has said whether they are there: it does not while its own menu has them
	uint32_t                            held    = 0;  // a bit for each PadButton
	std::optional<std::array<float, 3>> gaze    = {}; // of the eyes, as the head sees it
	bool                                no_menu = false; // their menu button does not arrive here, as far as is known: both sticks pressed stand in for it (ControllerPad)
	bool                                shapes  = false; // its buttons bear shapes, not letters
	std::string                         profile = {}; // of the controllers, OpenXR's name; empty: none was there yet

	[[nodiscard]] bool Has(PadButton b) const { return ((hands[LEFT].has | hands[RIGHT].has) >> static_cast<uint32_t>(b) & 1u) != 0; }
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_CONTROLLERSNOW_H_
