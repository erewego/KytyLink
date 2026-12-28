#ifndef KYTYLINK_APP_PLAYER_KNOWNPICTURE_H_
#define KYTYLINK_APP_PLAYER_KNOWNPICTURE_H_

#include "app/playerFeed.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// A picture that the app brings along coded and can also calculate, to see whether a graphics card unpacks right, and how fast. It is as large as both eyes of
// a headset, and made up: soft waves, and fine stripes in its lower part. There are two of it: in 4:2:0, and in full colour (`full`) with stripes in colour as well.
namespace KytyLink::KnownPicture {

inline constexpr uint32_t WIDTH  = 3840;
inline constexpr uint32_t HEIGHT = 1920;

// Brightness, then the two of colour at half the size or the same, a byte each.
std::vector<uint8_t> Planes(bool full);
constexpr size_t     Bytes(bool full) {
	return size_t {WIDTH} * HEIGHT * 3 / (full ? 1 : 2);
}

// How near `seen` comes to it, in dB: more is nearer.
struct Closeness {
	std::array<float, 3> planes = {};
	float                spot   = 0; // the worst 32x32 points of any: a broken piece hardly changes a whole picture

	[[nodiscard]] bool Right() const;
};
Closeness Compare(std::span<const uint8_t> seen, std::span<const uint8_t> right, bool full);

// Good as long as the program.
const PictureToShow& Coded(bool full);

} // namespace KytyLink::KnownPicture

#endif // KYTYLINK_APP_PLAYER_KNOWNPICTURE_H_
