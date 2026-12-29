#ifndef KYTYLINK_PROTOCOL_FKAT_H_
#define KYTYLINK_PROTOCOL_FKAT_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// FKAT, for measuring: a strip of blocks that the host draws into a picture, so that whoever sees the picture knows which one it is and when it was made, whatever has become of it on
// the way, and a bar at the left edge that shows whether all of it is one picture. Black and white, large enough to be read after coding with few bytes, in 4:2:0 and after 3840x2160
// became 1280x720.
//
// The strip lies in the middle of the upper edge. All of it is counted in cells, squares of a part of the picture's width (FKAT_ACROSS), so that another size of the picture
// changes nothing:
//
//   row 0, 1   the blocks. In the first column both are white, in the second black: that is where it begins, and what white and black are here. Then 88 bits, the highest first, two
//              in each column: a one is white
//   row 2      black
//   row 3      black, with a white bar that moves: for frame generation (FkatBar)
//   row 4      black
//
// with one column of black at each side.
//
// The bar goes from the top to the bottom, in FKAT_SEGMENTS of the same height. Each says by itself which picture it belongs to, so that a picture put together from two has two kinds of
// them, and where the one ends and the other begins is where it is torn. A segment is three columns and four rows of cells of its own (FkatPlace::EdgeCell):
//
//   white, black, and ten bits, the highest first, a one being white: 1 of a generated picture, the low 5 of FkatMark's count `shown`, 4 of a sum over these and the segment's number.
//   In every second segment black is white and white is black: what wears two neighbours down alike does not make the same of them.
//
// Beside it, for people and cameras, goes a stripe in one of 16 colours (FkatColour), another one for each picture.
//
// Neither says anything to the protocol: no message knows of them.
namespace KytyLink {

struct FkatMark {
	bool     generated = false;
	uint32_t frame     = 0; // of the title's, counted from 1 on; of a generated picture the later one of the two that it lies between. FKAT_FRAME_BITS of it go into the strip
	uint8_t  before    = 0; // of a generated one: so many frames before that one is the earlier one. 15: or more. 0: it is the title's own
	uint8_t  phase     = 0; // of a generated one: where between the two, in 256ths
	uint8_t  shown     = 0; // counted with each picture that is put up, in that order
	uint32_t at_us     = 0; // of the title's frame, or when the generated one was put up: the host's clock, NowUs, the low half

	bool operator==(const FkatMark&) const = default;
};

inline constexpr uint32_t FKAT_FRAME_BITS = 18;  // more than an hour with 60 a second
inline constexpr uint32_t FKAT_ACROSS     = 160; // cells over the picture. By a test, not by feeling: docs/FKAT.md of the emulator has what was tried
inline constexpr uint32_t FKAT_COLUMNS    = 48;
inline constexpr uint32_t FKAT_ROWS       = 5;
inline constexpr float    FKAT_BAR        = 2;   // cells that the moving bar is wide

inline constexpr uint32_t FKAT_SEGMENTS     = 24; // of the bar at the edge
inline constexpr uint32_t FKAT_EDGE_COLUMNS = 3;  // of a segment
inline constexpr uint32_t FKAT_EDGE_ROWS    = 4;
inline constexpr float    FKAT_EDGE_CELL    = 0.75f; // so wide is one of them, in cells of the strip,
inline constexpr float    FKAT_EDGE_COLOUR  = 1;     // and so wide the stripe in colour
inline constexpr uint32_t FKAT_EDGE_COUNT   = 32;    // the bar counts so far

// The strip in a picture of this size.
struct FkatPlace {
	uint32_t width  = 0; // of the picture, or of that part of it that the title fills
	uint32_t height = 0;
	uint32_t across = FKAT_ACROSS;

	struct Area {
		uint32_t x = 0, y = 0, width = 0, height = 0;
	};

	// Whether cells are large enough to be anything.
	[[nodiscard]] bool  Fits() const { return width >= across * 3 && height * 4 >= width; }
	[[nodiscard]] float Cell() const { return static_cast<float>(width) / static_cast<float>(across); }
	[[nodiscard]] Area  Whole() const { return Cells(0, 0, FKAT_COLUMNS, FKAT_ROWS); }
	[[nodiscard]] Area  Blocks() const { return Cells(0, 0, FKAT_COLUMNS, 3); } // with the black row under them
	[[nodiscard]] Area  Cells(float column, float row, float columns, float rows) const;
	// The bar at the edge: its black and white, the stripe in colour to the right of that, and some of the cells of a segment.
	[[nodiscard]] Area  Edge() const;
	[[nodiscard]] Area  EdgeColour() const;
	[[nodiscard]] Area  EdgeCells(uint32_t segment, float column, float row, float columns, float rows) const;
};

inline constexpr size_t FKAT_AREAS = 48; // at most, of white
// The white areas of the blocks, all else in Blocks() being black. How many.
size_t FkatBlocks(const FkatPlace& place, const FkatMark& mark, std::span<FkatPlace::Area, FKAT_AREAS> white);
inline constexpr size_t FKAT_EDGE_AREAS = size_t {FKAT_SEGMENTS} * FKAT_EDGE_ROWS * 2;
// The same of the bar at the edge, in Edge(). It says `generated` and `shown`.
size_t FkatEdgeBlocks(const FkatPlace& place, const FkatMark& mark, std::span<FkatPlace::Area, FKAT_EDGE_AREAS> white);
// The stripe's colour, red, green and blue from 0 to 1 as SDR has them. They come in a fixed order; each is unlike the three after it.
std::array<float, 3> FkatColour(uint32_t shown);
// The moving bar of a frame of this time. It goes from left to right at a steady rate, and begins anew.
FkatPlace::Area FkatBar(const FkatPlace& place, uint32_t at_us);
// Where its middle is, in cells from the left edge of the strip, and how far it goes in a second.
float           FkatBarAt(uint32_t at_us);
inline constexpr float    FKAT_BAR_FROM = 3, FKAT_BAR_TO = 45; // cells
inline constexpr uint32_t FKAT_BAR_US   = 1400000;             // from the one to the other

// Brightness as the picture has it: one number a pixel, of 8 bits or 16, 0 black.
struct FkatPixels {
	const uint8_t* bytes  = nullptr; // of the upper left pixel of FkatPlace::Whole(), or of Edge()
	size_t         stride = 0;       // bytes from one row to the next
	bool           wide   = false;   // 16 bits
};

struct FkatSeen {
	enum class What : uint8_t {
		Read,
		Nothing, // there is no black and white where it begins
		Broken   // there is, and the sum is wrong: something lies over it, or too little is left of it
	};
	What      what = What::Nothing;
	FkatMark mark;            // of Mark
	float     black = 0, white = 0; // from 0 to 1, where it begins
	float     worst = 0;       // of Read: how near the most doubtful block was to the middle between black and white. 1: as clear as can be, 0: a coin
	// The moving bar, looked for whatever the blocks say as long as there is black and white.
	bool      bar       = false;
	float     bar_at    = 0;   // its middle, in cells
	float     bar_wide  = 0;   // cells from its first bright place to its last. Two pictures laid over each other have two of them, and are wider than FKAT_BAR
};
FkatSeen ReadFkat(const FkatPlace& place, const FkatPixels& pixels);

// What the bar at the edge says of a picture.
struct FkatEdge {
	enum class What : uint8_t {
		Nothing, // there is no bar, or nothing is left of it
		Unread,  // less than half of it can be read, or of one piece nothing. That is no tear: a picture that was worn down looks so, and one that has the bar only in part
		Whole,   // all of it is of one picture, but for a few segments that cannot be read
		Torn     // two neighbouring segments or more are of another picture than those before them
	};
	// From `from` on, a part of the picture's height, right to within half a segment, it is this picture: FkatMark's `generated` and the low bits of its `shown`.
	struct Part {
		bool    generated = false;
		uint8_t shown     = 0;
		float   from      = 0;

		[[nodiscard]] bool Same(const Part& other) const { return generated == other.generated && shown == other.shown; }
	};
	What                what  = What::Nothing;
	uint32_t            read  = 0; // segments
	uint32_t            count = 0; // of the parts, from the top. More than there is room for are not told
	std::array<Part, 8> parts {};
};
// `strip`: what the strip of the same picture says. It lies beside the uppermost segment and counts as the uppermost part, so that a tear right below it is found as well.
FkatEdge ReadFkatEdge(const FkatPlace& place, const FkatPixels& pixels, const FkatSeen& strip);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_FKAT_H_
