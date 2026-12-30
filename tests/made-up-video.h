#ifndef KYTYLINK_TESTS_MADE_UP_VIDEO_H_
#define KYTYLINK_TESTS_MADE_UP_VIDEO_H_

#include "made-up-parts.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

// What a title would show, made up: soft colours that move, and over them, if wanted, a box that runs through the picture and its number as a row of squares.
// Every colour is a function of the place, so a test can say what has to be on the screen at any size.
struct MadeUpVideo {
	uint32_t width   = 1280; // of a flat picture, or of one eye
	uint32_t height  = 720;
	bool     eyes    = false;
	uint32_t columns = 0; // not 0: each eye is squeezed at its edges, and the tables spread it out to this size
	uint32_t rows    = 0;
	bool     marks   = true; // the box and the number
	bool     full    = false; // full colour, 4:4:4
	bool     hdr     = false; // its numbers are PQ: soft colours of up to 92 nits, the number in SDR's white of 203 and the box about as bright as 1000
};

// Red, green and blue from 0 to 1, at a place from 0 to 1 over the picture.
std::array<float, 3> MadeUpColour(const MadeUpVideo& video, uint32_t frame, int eye, float across, float down);
// Four bytes a pixel, as the title draws it: both eyes side by side, squeezed if they are. With `hdr` the upper 8 bits of each number.
std::vector<uint8_t> MadeUpPixels(const MadeUpVideo& video, uint32_t frame);
// PictureFacts::Tables() places.
std::vector<uint16_t> MadeUpTables(const MadeUpVideo& video);
// The number of the picture, of which 16 bits are drawn, from what a screen shows of a flat one with marks.
uint32_t ReadMadeUpNumber(std::span<const uint8_t> rgba, uint32_t width, uint32_t height);

// The host's coder, on a graphics card of its own. One picture takes a processor some 10 to 300 ms, by its size, because its pixels are made there: who wants
// 60 a second makes some first and sends them again and again. Each picture stands for itself.
class MadeUpCoder {
public:
	MadeUpCoder();
	~MadeUpCoder();
	MadeUpCoder(const MadeUpCoder&)            = delete;
	MadeUpCoder& operator=(const MadeUpCoder&) = delete;

	// False: no graphics card here can do it.
	bool Begin();
	// Instead of that: without a graphics card (processor-coder.h).
	void BeginOnProcessor();
	// At most so many bytes, in packets of `most_packet` at most, but for a few of the first ones.
	bool Make(const MadeUpVideo& video, uint32_t frame, size_t bytes, MadeUpPicture& picture, size_t most_packet = KytyLink::PIECE_BYTES);
	// Or other pixels, four bytes each, of coded_width * coded_height, both even.
	bool Code(std::span<const uint8_t> rgba, const KytyLink::PictureFacts& facts, std::span<const uint16_t> tables, size_t bytes, MadeUpPicture& picture,
	          size_t most_packet = KytyLink::PIECE_BYTES);
	// Three numbers of 10 bits each: in HDR, or SDR that is fine, as facts.colour says.
	bool CodeTen(std::span<const uint16_t> rgb, const KytyLink::PictureFacts& facts, size_t bytes, MadeUpPicture& picture, size_t most_packet = KytyLink::PIECE_BYTES);

private:
	struct Parts;
	std::unique_ptr<Parts> m;
};

#endif // KYTYLINK_TESTS_MADE_UP_VIDEO_H_
