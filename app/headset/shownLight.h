#ifndef KYTYLINK_APP_HEADSET_SHOWNLIGHT_H_
#define KYTYLINK_APP_HEADSET_SHOWNLIGHT_H_

#include <cmath>

// How bright a title's picture is shown in a headset, by the player's steps of Brightness (0: as it came). All of it is here.
namespace KytyLink {

// The picture's own numbers, 0 to 1, to this power. Black and the brightest stay where they are, so nothing is cut off, and what is dark gains most: titles for a headset are made
// for an OLED, and an LCD loses their darkest parts. Each step is the same to the eye. Five up: a tenth becomes a fifth, a half 0.61.
inline float CurveOf(int steps) {
	return std::exp2(static_cast<float>(-steps) / 10);
}

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_SHOWNLIGHT_H_
