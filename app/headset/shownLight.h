#ifndef KYTYLINK_APP_HEADSET_SHOWNLIGHT_H_
#define KYTYLINK_APP_HEADSET_SHOWNLIGHT_H_

#include <cmath>

// How bright a VR title's eyes are shown in a headset, by the player's steps of Brightness for VR (0: as they came). All of it is here. A flat picture is not touched by it.
namespace KytyLink {

// The picture's own numbers, 0 to 1, to this power. Black and the brightest stay where they are, so nothing is cut off, and what is dark gains most: titles for a headset are made
// for an OLED, and an LCD loses their darkest parts. Each step is the same to the eye. Five up: a tenth becomes a fifth, a half 0.61.
inline float CurveOf(int steps) {
	return std::exp2(static_cast<float>(-steps) / 10);
}

// The same where the headset shows HDR, and each number has its nits. A picture that a title made for a PS VR2 ends at that panel's brightest: about 265 nits to the eye (a published
// measurement, 2023; Sony names no number). It is put there and no higher: there is no light in it that would belong above. An SDR picture on its plane has white where
// ITU-R BT.2408 has it beside HDR. Five steps up are twice as much.
inline constexpr float VR_PEAK_NITS   = 265;
inline constexpr float SDR_WHITE_NITS = 203;
inline float NitsOf(bool eyes, int steps) {
	return eyes ? VR_PEAK_NITS * std::exp2(static_cast<float>(steps) / 5) : SDR_WHITE_NITS;
}

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_SHOWNLIGHT_H_
