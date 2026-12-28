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
		std::optional<Pose> aim     = {};    // where it points, along -z
		float               trigger = 0;     // 0 to 1
		float               squeeze = 0;
		float               stick_x = 0; // -1 to 1, right is positive
		float               stick_y = 0; // up is positive
	};

	std::array<Hand, 2>                 hands   = {}; // left, right
	uint32_t                            held    = 0;  // a bit for each PadButton
	uint32_t                            has     = 0;  // which there are
	std::optional<std::array<float, 3>> gaze    = {}; // of the eyes, as the head sees it
	std::string                         profile = {}; // of the controllers, OpenXR's name; empty: none was there yet
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_CONTROLLERSNOW_H_
