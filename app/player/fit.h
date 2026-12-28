#ifndef KYTYLINK_APP_PLAYER_FIT_H_
#define KYTYLINK_APP_PLAYER_FIT_H_

#include <cstddef>
#include <cstdint>
#include <span>

// Where a picture lies on the screen, and which of its pixels each pixel of the screen is made of. Sums alone, no graphics.
namespace KytyLink {

struct Placed {
	int32_t  x      = 0;
	int32_t  y      = 0;
	uint32_t width  = 0;
	uint32_t height = 0;

	bool operator==(const Placed&) const = default;
};

// As large as it goes without changing its shape, in the middle.
Placed FitInto(uint32_t area_width, uint32_t area_height, uint32_t shape_width, uint32_t shape_height);

// One way of a picture, across or down. The filter is Catmull-Rom's: pixel for pixel it changes nothing, a larger picture stays sharp, and for a smaller
// one it is as much wider as the picture has pixels for each of the screen, so that nothing is left out and fine patterns do not flicker.
struct Axis {
	uint32_t screen = 0; // pixels
	uint32_t source = 0; // pixels
	// Where the source is squeezed: for each of `places` even steps over the whole where that lies in it (PictureFacts::columns, rows), numbers of 16 bits,
	// the lower byte first. Empty: it is even already.
	std::span<const uint8_t> places;
};

inline constexpr uint32_t MOST_TAPS = 64; // a picture 16 times as large as its place; beyond that pixels are left out

// How many pixels at most one of the screen is made of.
uint32_t FilterTaps(const Axis& axis);
// What `out` needs: for each pixel of the screen the first one of the source and `taps` shares, which make 1 together. The first may lie before the
// source and the last beyond it: its edge goes on there.
constexpr size_t FilterRoom(const Axis& axis, uint32_t taps) {
	return size_t {axis.screen} * (taps + 1);
}
void MakeFilter(const Axis& axis, uint32_t taps, std::span<float> out);

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYER_FIT_H_
