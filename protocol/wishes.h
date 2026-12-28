#ifndef KYTYLINK_PROTOCOL_WISHES_H_
#define KYTYLINK_PROTOCOL_WISHES_H_

#include <algorithm>
#include <cstdint>

// What the player at the app wants of the pictures. It is said with the greeting, and again with a later one when it changes (greeting.h).
namespace KytyLink {

// How SDR is made of an HDR picture: what becomes of all that is brighter than the screen can show.
enum class ToneMapping : uint16_t {
	Natural    = 1, // as an SDR TV is given it: only the brightest quarter gives way
	Highlights = 2, // it begins sooner, so that bright parts keep more of what is in them
	Contrast   = 3  // it begins late, and dark and bright are farther apart
};

inline constexpr uint32_t LEAST_SDR_WHITE = 100; // nits
inline constexpr uint32_t USUAL_SDR_WHITE = 203; // ITU-R BT.2408
inline constexpr uint32_t MOST_SDR_WHITE  = 300;

struct SdrLook {
	uint32_t    white_nits = USUAL_SDR_WHITE; // so bright a place in the HDR picture becomes the screen's white: less makes all brighter
	ToneMapping tone       = ToneMapping::Natural;

	bool operator==(const SdrLook&) const = default;
};
// Whatever came over the network, something that can be drawn.
constexpr SdrLook Checked(SdrLook look) {
	const bool known = look.tone == ToneMapping::Natural || look.tone == ToneMapping::Highlights || look.tone == ToneMapping::Contrast;
	return {std::clamp(look.white_nits, LEAST_SDR_WHITE, MOST_SDR_WHITE), known ? look.tone : ToneMapping::Natural};
}

// The most that the pictures may take of the network, in kbit/s; 0: as much as they need.
inline constexpr uint32_t LEAST_CEILING = 5000;
inline constexpr uint32_t MOST_CEILING  = 10000000;
constexpr uint32_t CheckedCeiling(uint64_t kbit) {
	return kbit == 0 ? 0 : static_cast<uint32_t>(std::clamp<uint64_t>(kbit, LEAST_CEILING, MOST_CEILING));
}

// The most pictures in 1000 s that the app wants: no more than its screen has refreshes, and fewer when its player says so; 0: it does not say.
inline constexpr uint32_t LEAST_PICTURE_RATE = 1000;
inline constexpr uint32_t MOST_PICTURE_RATE  = 1000000;
constexpr uint32_t CheckedPictureRate(uint64_t rate) {
	return rate == 0 ? 0 : static_cast<uint32_t>(std::clamp<uint64_t>(rate, LEAST_PICTURE_RATE, MOST_PICTURE_RATE));
}

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_WISHES_H_
