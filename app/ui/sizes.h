#ifndef KYTYLINK_APP_UI_SIZES_H_
#define KYTYLINK_APP_UI_SIZES_H_

#include "app/ui/data.h"

#include <algorithm>
#include <array>

namespace KytyLink {

inline constexpr int SETTING_CONTROLLERS = 0;
inline constexpr int SETTING_PICTURE     = 1;
inline constexpr int SETTING_SOUND       = 2;
inline constexpr int SETTING_EYES        = 3; // only in a headset that follows them
inline constexpr int SETTING_HDR         = 4;
inline constexpr int SETTING_BITRATE     = 5;
inline constexpr int SETTING_BRIGHTNESS  = 6;
inline constexpr int SETTING_TONE        = 7;

// In Mbit/s; the first is automatic.
inline constexpr std::array<uint32_t, 5> BITRATES         = {0, 50, 100, 200, 400};
inline constexpr int                     BRIGHTNESS_STEPS = 5; // each way

// What the settings offer; the first is automatic.
inline constexpr std::array<PictureSize, 5> PICTURE_SIZES = {{{0, 0}, {1280, 800}, {1920, 1080}, {2560, 1440}, {3840, 2160}}};

inline PictureSize NextSize(const PictureSize& now, int by) {
	const auto at    = std::find(PICTURE_SIZES.begin(), PICTURE_SIZES.end(), now);
	const int  count = static_cast<int>(PICTURE_SIZES.size());
	return at == PICTURE_SIZES.end() ? PICTURE_SIZES[0] : PICTURE_SIZES[static_cast<size_t>((static_cast<int>(at - PICTURE_SIZES.begin()) + count + by) % count)];
}

// The smallest one when it is automatic: what that came to, the app does not know. The same one: there is none smaller.
inline PictureSize SmallerThan(const PictureSize& now) {
	if (now.width == 0) {
		return PICTURE_SIZES[1];
	}
	PictureSize smaller = now;
	for (const auto& s: PICTURE_SIZES) {
		smaller = s.width != 0 && s.width < now.width ? s : smaller;
	}
	return smaller;
}

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_SIZES_H_
