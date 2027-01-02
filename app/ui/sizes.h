#ifndef KYTYLINK_APP_UI_SIZES_H_
#define KYTYLINK_APP_UI_SIZES_H_

#include "app/ui/data.h"

#include <algorithm>
#include <array>

namespace KytyLink {

inline constexpr int SETTING_CONTROLLERS = 0;
inline constexpr int SETTING_SWAP        = 13;
inline constexpr int SETTING_PADS_BEHIND = 14; // not in a headset
inline constexpr int SETTING_PICTURE     = 1;
inline constexpr int SETTING_FULLSCREEN  = 10; // not in a headset
inline constexpr int SETTING_SOUND       = 2;
inline constexpr int SETTING_MUTE_BEHIND = 11; // not in a headset
inline constexpr int SETTING_WARNS       = 12; // not in a headset
inline constexpr int SETTING_EYES        = 3; // only in a headset that follows them
inline constexpr int SETTING_HDR         = 4;
inline constexpr int SETTING_BITRATE     = 5;
inline constexpr int SETTING_BRIGHTNESS  = 6;
inline constexpr int SETTING_TONE        = 7;
inline constexpr int SETTING_FRAME_RATE  = 8; // not in a headset
inline constexpr int SETTING_FULL_COLOUR = 9; // the same
inline constexpr int SETTING_PACING      = 15; // the same

inline constexpr int SETTING_TRACKPADS   = 16; // only with a pad that has two
inline constexpr int SETTING_CLICK       = 17; // only with one that this app makes click
inline constexpr int SETTING_GYRO        = 18; // only with a Steam Deck's own
inline constexpr int SETTING_GYRO_HAND   = 19; // only in a headset
inline constexpr int SETTING_UPDATES     = 20; // only where the app can look for them
inline constexpr int SETTING_TV          = 21; // only while a title runs that is for the headset

// In parts of a hundred of the controller's own strength, as Kyty has them.
inline constexpr std::array<uint32_t, 6> CLICKS = {0, 25, 50, 100, 150, 200};
static_assert(std::ranges::find(CLICKS, Settings().click) != CLICKS.end());

// In Mbit/s; the first is automatic.
inline constexpr std::array<uint32_t, 8> BITRATES         = {0, 50, 100, 200, 300, 400, 600, 800};
inline constexpr int                     BRIGHTNESS_STEPS = 5; // each way
static_assert(std::ranges::find(BITRATES, Settings().most_mbit) != BITRATES.end(), "KYTYLINK_USUAL_MBIT is not one of them");

// Frames a second; the first is automatic. Those that the screen cannot show are left out.
inline constexpr std::array<uint32_t, 6> FRAME_RATES = {0, 30, 40, 60, 90, 120};

// `screen`: AppState::screen_rate. One of 59.94 Hz shows 60.
constexpr bool CanShow(uint32_t frame_rate, uint32_t screen) {
	return uint64_t {frame_rate} * 1000 <= uint64_t {screen} + screen / 100;
}

inline uint32_t NextFrameRate(uint32_t now, int by, uint32_t screen) {
	const auto found = std::find(FRAME_RATES.begin(), FRAME_RATES.end(), now);
	const int  count = static_cast<int>(FRAME_RATES.size());
	int        at    = found != FRAME_RATES.end() ? static_cast<int>(found - FRAME_RATES.begin()) : 0;
	do {
		at = (at + count + by) % count;
	} while (!CanShow(FRAME_RATES[static_cast<size_t>(at)], screen)); // (automatic can always be)
	return FRAME_RATES[static_cast<size_t>(at)];
}

// Even is left out where this screen has too few refreshes for it (Figures::even_fits).
constexpr FramePacing NextPacing(FramePacing now, int by, bool even_fits) {
	const auto next = [by](FramePacing p) { return static_cast<FramePacing>((static_cast<int>(p) + 3 + by) % 3); };
	return next(now) == FramePacing::Even && !even_fits ? next(FramePacing::Even) : next(now);
}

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
