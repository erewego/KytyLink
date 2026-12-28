#ifndef KYTYLINK_PROTOCOL_OVERLAYCODE_H_
#define KYTYLINK_PROTOCOL_OVERLAYCODE_H_

#include <cstddef>
#include <cstdint>
#include <span>

// Packs a menu's picture and unpacks it again, without loss: 8 bits each of red, green, blue and alpha. Made for large even areas, soft edges and text:
// pixels that repeat the row above or the pixel before take no time and no room.
//
// The table, the small steps of two bits and the larger ones that follow green are those of the QOI format by Dominic Szablewski (https://qoiformat.org).
//
// The first byte says how the pixels follow, row after row without gaps:
//   0  as they are
//   1  as steps, each for one pixel or for a run that may go on into the next rows. "Before" is the pixel one to the left, or the end
//      of the row above; above the first row and before the first pixel everything is 0. Numbers are little endian, differences wrap.
//        00iiiiii           the pixel in place i of the table: 64 places, each has the last single pixel whose Place() it is
//        01rrggbb           before, with r, g, b changed by -2..1
//        10gggggg rrrrbbbb  before, with g changed by -32..31, and r and b by that and -8..7
//        110aaaaa           before, with only a changed by -16..15 (shadows)
//        1110nnnn [more]    n + 1 pixels as above them; n = 15: and `more` on top, 7 bits a byte, lowest first, top bit: goes on
//        1111nnnn [more]    n + 1 pixels as the one before; n = 11 the last, with `more`
//        11111100 r g b     a as before
//        11111101 r g b a
//        11111110 d         before, with all four changed by d (white text on nothing)
namespace KytyLink {

// What EncodeOverlay needs to write to. The result is never more than 1 + 4 bytes a pixel, but it sees that only at the end of a row.
constexpr size_t OverlayCodeRoom(uint32_t width, uint32_t height) {
	return 1 + size_t {width} * height * 4 + 5 * size_t {width} + 18;
}

// The size of the result; 0: no pixels, more than 2^31, a stride shorter than a row, or less room than that.
size_t EncodeOverlay(const uint8_t* rgba, size_t stride, uint32_t width, uint32_t height, std::span<uint8_t> out);
// False: `in` is not a picture of this size. Then part of the rows may be written, but never anything outside them.
bool DecodeOverlay(std::span<const uint8_t> in, uint32_t width, uint32_t height, uint8_t* rgba, size_t stride);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_OVERLAYCODE_H_
