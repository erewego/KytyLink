#ifndef KYTYLINK_PROTOCOL_FRAMEMARK_H_
#define KYTYLINK_PROTOCOL_FRAMEMARK_H_

#include <cstddef>
#include <cstdint>
#include <span>

// For measuring: a strip of blocks that the host draws into a picture, so that whoever sees the picture knows which one it is and when it was made, whatever has become of it on
// the way. Black and white, large enough to be read after coding with few bytes, in 4:2:0 and after 3840x2160 became 1280x720.
//
// The strip lies in the middle of the upper edge. All of it is counted in cells, squares of a part of the picture's width (MARK_ACROSS), so that another size of the picture
// changes nothing:
//
//   row 0, 1   the blocks. In the first column both are white, in the second black: that is where it begins, and what white and black are here. Then 88 bits, the highest first, two
//              in each column: a one is white
//   row 2      black
//   row 3      black, with a white bar that moves: for frame generation (MarkBar)
//   row 4      black
//
// with one column of black at each side. It says nothing to the protocol: no message knows of it.
namespace KytyLink {

struct PictureMark {
	bool     generated = false;
	uint32_t frame     = 0; // of the title's, counted from 1 on; of a generated picture the later one of the two that it lies between. MARK_FRAME_BITS of it go into the strip
	uint8_t  before    = 0; // of a generated one: so many frames before that one is the earlier one. 15: or more. 0: it is the title's own
	uint8_t  phase     = 0; // of a generated one: where between the two, in 256ths
	uint8_t  shown     = 0; // counted with each picture that is put up, in that order
	uint32_t at_us     = 0; // of the title's frame, or when the generated one was put up: the host's clock, NowUs, the low half

	bool operator==(const PictureMark&) const = default;
};

inline constexpr uint32_t MARK_FRAME_BITS = 18;  // more than an hour with 60 a second
inline constexpr uint32_t MARK_ACROSS     = 160; // cells over the picture. By a test, not by feeling: docs/FRAME-MARKS.md has what was tried
inline constexpr uint32_t MARK_COLUMNS    = 48;
inline constexpr uint32_t MARK_ROWS       = 5;
inline constexpr float    MARK_BAR        = 2;   // cells that the bar is wide

// The strip in a picture of this size.
struct MarkPlace {
	uint32_t width  = 0; // of the picture, or of that part of it that the title fills
	uint32_t height = 0;
	uint32_t across = MARK_ACROSS;

	struct Area {
		uint32_t x = 0, y = 0, width = 0, height = 0;
	};

	// Whether cells are large enough to be anything.
	[[nodiscard]] bool  Fits() const { return width >= across * 3 && height * 4 >= width; }
	[[nodiscard]] float Cell() const { return static_cast<float>(width) / static_cast<float>(across); }
	[[nodiscard]] Area  Whole() const { return Cells(0, 0, MARK_COLUMNS, MARK_ROWS); }
	[[nodiscard]] Area  Blocks() const { return Cells(0, 0, MARK_COLUMNS, 3); } // with the black row under them
	[[nodiscard]] Area  Cells(float column, float row, float columns, float rows) const;
};

inline constexpr size_t MARK_AREAS = 48; // at most, of white
// The white areas of the blocks, all else in Blocks() being black. How many.
size_t MarkBlocks(const MarkPlace& place, const PictureMark& mark, std::span<MarkPlace::Area, MARK_AREAS> white);
// The bar of a frame of this time. It goes from left to right at a steady rate, and begins anew.
MarkPlace::Area MarkBar(const MarkPlace& place, uint32_t at_us);
// Where its middle is, in cells from the left edge of the strip, and how far it goes in a second.
float           MarkBarAt(uint32_t at_us);
inline constexpr float    MARK_BAR_FROM = 3, MARK_BAR_TO = 45; // cells
inline constexpr uint32_t MARK_BAR_US   = 1400000;             // from the one to the other

// Brightness as the picture has it: one number a pixel, of 8 bits or 16, 0 black.
struct MarkPixels {
	const uint8_t* bytes  = nullptr; // of the upper left pixel of MarkPlace::Whole()
	size_t         stride = 0;       // bytes from one row to the next
	bool           wide   = false;   // 16 bits
};

struct MarkSeen {
	enum class What : uint8_t {
		Mark,
		Nothing, // there is no black and white where it begins
		Broken   // there is, and the sum is wrong: something lies over it, or too little is left of it
	};
	What      what = What::Nothing;
	PictureMark mark;            // of Mark
	float     black = 0, white = 0; // from 0 to 1, where it begins
	float     worst = 0;       // of Mark: how near the most doubtful block was to the middle between black and white. 1: as clear as can be, 0: a coin
	// The bar, looked for whatever the blocks say as long as there is black and white.
	bool      bar       = false;
	float     bar_at    = 0;   // its middle, in cells
	float     bar_wide  = 0;   // cells from its first bright place to its last. Two pictures laid over each other have two of them, and are wider than MARK_BAR
};
MarkSeen ReadFrameMark(const MarkPlace& place, const MarkPixels& pixels);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_FRAMEMARK_H_
