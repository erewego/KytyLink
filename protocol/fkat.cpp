#include "protocol/fkat.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace KytyLink {

namespace {

constexpr uint32_t BITS       = 88;
constexpr uint32_t FIRST      = 3; // the column of the first bits: one of black, and two that say where it begins
constexpr float    LEAST_STEP = 0.15f; // from black to white, below which there is nothing
constexpr float    BRIGHT     = 0.3f;  // of the moving bar: more than this part of the way from black to white
static_assert(FIRST + BITS / 2 + 1 == FKAT_COLUMNS);

// Of a segment of the bar at the edge.
constexpr uint32_t EDGE_CELLS = FKAT_EDGE_COLUMNS * FKAT_EDGE_ROWS;
constexpr float    EDGE_SURE  = 0.25f; // every cell is to be so far from the middle between black and white, or the segment is not read. 1: black or white
constexpr uint32_t EDGE_RUN   = 2;     // so many neighbours have to say the same before it counts
constexpr uint32_t EDGE_GAP   = 2;     // so many neighbours may say nothing in a picture that is called whole

using Bits = std::array<uint8_t, BITS / 8>;

// CRC-16 with the polynomial 0x1021, begun with all ones.
uint16_t Sum(const Bits& bits) {
	uint32_t sum = 0xffff;
	for (size_t i = 0; i + 2 < bits.size(); i++) {
		sum ^= uint32_t {bits[i]} << 8u;
		for (int bit = 0; bit < 8; bit++) {
			sum = (sum & 0x8000u) != 0 ? sum << 1u ^ 0x1021u : sum << 1u;
		}
	}
	return static_cast<uint16_t>(sum);
}

// Writes or reads one number after the other, the highest bit first.
class Row {
public:
	explicit Row(Bits& bits): m_bits(bits) {}
	void Put(uint32_t value, uint32_t count) {
		for (uint32_t i = count; i-- > 0; m_at++) {
			m_bits[m_at / 8] = static_cast<uint8_t>(m_bits[m_at / 8] | (value >> i & 1u) << (7 - m_at % 8));
		}
	}
	uint32_t Take(uint32_t count) {
		uint32_t value = 0;
		for (uint32_t i = 0; i < count; i++, m_at++) {
			value = value << 1u | (m_bits[m_at / 8] >> (7 - m_at % 8) & 1u);
		}
		return value;
	}

private:
	Bits&    m_bits;
	uint32_t m_at = 0;
};

Bits BitsOf(const FkatMark& m) {
	Bits bits {};
	Row  row(bits);
	row.Put(0, 1); // another form of it would have a one here
	row.Put(m.generated ? 1 : 0, 1);
	row.Put(m.frame, FKAT_FRAME_BITS);
	row.Put(std::min<uint32_t>(m.before, 15), 4);
	row.Put(m.phase, 8);
	row.Put(m.shown, 8);
	row.Put(m.at_us, 32);
	row.Put(Sum(bits), 16);
	return bits;
}

bool MarkOf(Bits& bits, FkatMark& m) {
	Row        row(bits);
	const bool other = row.Take(1) != 0;
	m.generated      = row.Take(1) != 0;
	m.frame          = row.Take(FKAT_FRAME_BITS);
	m.before         = static_cast<uint8_t>(row.Take(4));
	m.phase          = static_cast<uint8_t>(row.Take(8));
	m.shown          = static_cast<uint8_t>(row.Take(8));
	m.at_us          = row.Take(32);
	return !other && row.Take(16) == Sum(bits);
}
static_assert(1 + 1 + FKAT_FRAME_BITS + 4 + 8 + 8 + 32 + 16 == BITS);

// The cells of a segment, the first one the highest bit: white, black, then what it says with a sum of four bits (x^4 + x + 1). With the segment's number in it the code is a Hamming one
// of 15 bits: what two pictures have in the same segment differs in three cells or more.
uint32_t EdgeWord(uint32_t segment, bool generated, uint32_t shown) {
	const uint32_t says = (generated ? FKAT_EDGE_COUNT : 0) | shown % FKAT_EDGE_COUNT;
	uint32_t       sum  = (segment << 6u | says) << 4u;
	for (uint32_t bit = 15; bit-- > 4;) {
		sum ^= (sum >> bit & 1u) != 0 ? 0x13u << (bit - 4) : 0;
	}
	const uint32_t word = 0x800u | says << 4u | sum;
	return segment % 2 == 0 ? word : ~word & 0xfffu;
}
static_assert(EDGE_CELLS == 12 && FKAT_SEGMENTS <= 32 && FKAT_EDGE_COUNT == 32);

class Strip {
public:
	Strip(const FkatPlace& place, const FkatPixels& pixels, const FkatPlace::Area& whole): m_place(place), m_pixels(pixels), m_whole(whole) {}

	// The middle half of a cell each way, for its edges are washed out.
	[[nodiscard]] float Cell(uint32_t column, uint32_t row) const {
		return Mean(static_cast<float>(column) + 0.25f, static_cast<float>(row) + 0.25f, 0.5f, 0.5f);
	}
	[[nodiscard]] float Mean(float column, float row, float columns, float rows) const {
		return Mean(m_place.Cells(column, row, columns, rows));
	}
	[[nodiscard]] float Mean(const FkatPlace::Area& a) const {
		const auto x   = a.x - std::min(a.x, m_whole.x);
		double     sum = 0;
		for (uint32_t y = a.y; y < a.y + a.height; y++) {
			for (uint32_t i = x; i < x + a.width; i++) {
				sum += At(i, y);
			}
		}
		return static_cast<float>(sum / (double {static_cast<float>(a.width)} * a.height));
	}
	[[nodiscard]] float    At(uint32_t x, uint32_t y) const {
		const uint8_t* const row = m_pixels.bytes + y * m_pixels.stride;
		if (!m_pixels.wide) {
			return static_cast<float>(row[x]) / 255.0f;
		}
		uint16_t value = 0;
		std::memcpy(&value, row + size_t {x} * 2, sizeof(value));
		return static_cast<float>(value) / 65535.0f;
	}
	[[nodiscard]] const FkatPlace::Area& Whole() const { return m_whole; }

private:
	const FkatPlace&      m_place;
	const FkatPixels&     m_pixels;
	const FkatPlace::Area m_whole;
};

void FindBar(const FkatPlace& place, const Strip& strip, FkatSeen& seen) {
	const auto  row  = place.Cells(1, 3.25f, FKAT_COLUMNS - 2, 0.5f);
	const float cell = place.Cell(), step = seen.white - seen.black;
	const auto  left = strip.Whole().x;
	double      sum = 0, places = 0;
	uint32_t    first = UINT32_MAX, last = 0;
	for (uint32_t x = row.x - left; x < row.x - left + row.width; x++) {
		float light = 0;
		for (uint32_t y = row.y; y < row.y + row.height; y++) {
			light += strip.At(x, y);
		}
		light = std::clamp((light / static_cast<float>(row.height) - seen.black) / step, 0.0f, 1.0f);
		if (light > BRIGHT) {
			first = std::min(first, x);
			last  = x;
			sum += light;
			places += light * (static_cast<double>(x) + 0.5);
		}
	}
	if (first == UINT32_MAX) {
		return;
	}
	seen.bar      = true;
	seen.bar_at   = static_cast<float>(places / sum / cell);
	seen.bar_wide = static_cast<float>(last + 1 - first) / cell;
}

// What a segment says. False: it cannot be read.
bool ReadSegment(const FkatPlace& place, const Strip& edge, uint32_t segment, FkatEdge::Part& says) {
	std::array<float, EDGE_CELLS> light {};
	for (uint32_t i = 0; i < EDGE_CELLS; i++) {
		light[i] = edge.Mean(place.EdgeCells(segment, static_cast<float>(i % FKAT_EDGE_COLUMNS) + 0.25f, static_cast<float>(i / FKAT_EDGE_COLUMNS) + 0.25f, 0.5f, 0.5f));
	}
	const auto [low, high] = std::minmax_element(light.begin(), light.end());
	const float black = *low, step = *high - *low;
	if (step < LEAST_STEP) {
		return false;
	}
	uint32_t word = 0;
	for (const float l: light) {
		const float sure = (l - black) / step * 2 - 1;
		if (std::abs(sure) < EDGE_SURE) {
			return false;
		}
		word = word << 1u | (sure > 0 ? 1u : 0u);
	}
	const uint32_t bits = (segment % 2 == 0 ? word : ~word) >> 4u;
	says                = {.generated = (bits & FKAT_EDGE_COUNT) != 0, .shown = static_cast<uint8_t>(bits % FKAT_EDGE_COUNT)};
	return word == EdgeWord(segment, says.generated, says.shown);
}

} // namespace

FkatPlace::Area FkatPlace::Edge() const {
	return EdgeCells(0, 0, 0, FKAT_EDGE_COLUMNS, FKAT_SEGMENTS * FKAT_EDGE_ROWS);
}

FkatPlace::Area FkatPlace::EdgeColour() const {
	return EdgeCells(0, FKAT_EDGE_COLUMNS, 0, FKAT_EDGE_COLOUR / FKAT_EDGE_CELL, FKAT_SEGMENTS * FKAT_EDGE_ROWS);
}

FkatPlace::Area FkatPlace::EdgeCells(uint32_t segment, float column, float row, float columns, float rows) const {
	const float cell_x = Cell() * FKAT_EDGE_CELL, cell_y = static_cast<float>(height) / (FKAT_SEGMENTS * FKAT_EDGE_ROWS), top = static_cast<float>(segment * FKAT_EDGE_ROWS) + row;
	const auto  place = [](float at) { return static_cast<uint32_t>(std::lround(at)); };
	Area        a {.x = place(column * cell_x), .y = place(top * cell_y)};
	a.width  = std::max(place((column + columns) * cell_x), a.x + 1) - a.x;
	a.height = std::max(place((top + rows) * cell_y), a.y + 1) - a.y;
	return a;
}

FkatPlace::Area FkatPlace::Cells(float column, float row, float columns, float rows) const {
	const float cell = Cell(), left = std::floor((static_cast<float>(width) - cell * static_cast<float>(FKAT_COLUMNS)) / 2);
	const auto  place = [&](float from, float cells) { return static_cast<uint32_t>(std::lround(from + cells * cell)); };
	Area        a {.x = place(left, column), .y = place(0, row)};
	a.width  = std::max(place(left, column + columns), a.x + 1) - a.x;
	a.height = std::max(place(0, row + rows), a.y + 1) - a.y;
	return a;
}

size_t FkatBlocks(const FkatPlace& place, const FkatMark& mark, std::span<FkatPlace::Area, FKAT_AREAS> white) {
	const Bits bits  = BitsOf(mark);
	size_t     count = 0;
	white[count++]   = place.Cells(1, 0, 1, 2);
	const auto is    = [&](uint32_t row, uint32_t i) {
		const uint32_t bit = i * 2 + row;
		return (bits[bit / 8] >> (7 - bit % 8) & 1u) != 0;
	};
	for (uint32_t row = 0; row < 2; row++) {
		for (uint32_t i = 0; i < BITS / 2;) { // those beside each other are one
			uint32_t end = i;
			while (end < BITS / 2 && is(row, end)) {
				end++;
			}
			if (end != i) {
				white[count++] = place.Cells(static_cast<float>(FIRST + i), static_cast<float>(row), static_cast<float>(end - i), 1);
			}
			i = end + 1;
		}
	}
	return count;
}
static_assert(1 + 2 * (BITS / 4) <= FKAT_AREAS);

size_t FkatEdgeBlocks(const FkatPlace& place, const FkatMark& mark, std::span<FkatPlace::Area, FKAT_EDGE_AREAS> white) {
	size_t count = 0;
	for (uint32_t segment = 0; segment < FKAT_SEGMENTS; segment++) {
		const uint32_t word = EdgeWord(segment, mark.generated, mark.shown);
		for (uint32_t row = 0; row < FKAT_EDGE_ROWS; row++) {
			const auto is = [&](uint32_t column) { return (word >> (EDGE_CELLS - 1 - row * FKAT_EDGE_COLUMNS - column) & 1u) != 0; };
			for (uint32_t i = 0; i < FKAT_EDGE_COLUMNS;) { // those beside each other are one
				uint32_t end = i;
				while (end < FKAT_EDGE_COLUMNS && is(end)) {
					end++;
				}
				if (end != i) {
					white[count++] = place.EdgeCells(segment, static_cast<float>(i), static_cast<float>(row), static_cast<float>(end - i), 1);
				}
				i = end + 1;
			}
		}
	}
	return count;
}
static_assert(FKAT_EDGE_COLUMNS <= 4);

std::array<float, 3> FkatColour(uint32_t shown) {
	static constexpr std::array<std::array<float, 3>, 16> COLOURS = {{
	    {0, 0, 1}, {1, 0.5f, 0.75f}, {0, 0.4f, 0.2f}, {1, 0.5f, 0}, {0, 0, 0.45f}, {1, 1, 1}, {0.5f, 1, 0}, {0.45f, 0, 0}, // blue, pink, dark green, orange, navy, white, lime, dark red
	    {1, 0, 1}, {0, 0.45f, 0.5f}, {1, 1, 0}, {1, 0, 0}, {0.5f, 0, 1}, {0, 1, 1}, {0.5f, 0.35f, 0}, {0, 1, 0}, // magenta, teal, yellow, red, violet, cyan, brown, green
	}};
	return COLOURS[shown % COLOURS.size()];
}

float FkatBarAt(uint32_t at_us) {
	return FKAT_BAR_FROM + (FKAT_BAR_TO - FKAT_BAR_FROM) * static_cast<float>(at_us % FKAT_BAR_US) / static_cast<float>(FKAT_BAR_US);
}

FkatPlace::Area FkatBar(const FkatPlace& place, uint32_t at_us) {
	return place.Cells(FkatBarAt(at_us) - FKAT_BAR / 2, 3, FKAT_BAR, 1);
}

FkatSeen ReadFkat(const FkatPlace& place, const FkatPixels& pixels) {
	FkatSeen seen;
	if (!place.Fits() || pixels.bytes == nullptr) {
		return seen;
	}
	const Strip strip(place, pixels, place.Whole());
	const float whites[] = {strip.Cell(1, 0), strip.Cell(1, 1)}, blacks[] = {strip.Cell(2, 0), strip.Cell(2, 1), strip.Cell(1, 2)};
	seen.white = (whites[0] + whites[1]) / 2;
	seen.black = (blacks[0] + blacks[1] + blacks[2]) / 3;
	const float step = seen.white - seen.black;
	if (step < LEAST_STEP || std::min(whites[0], whites[1]) < seen.black + step / 2 || std::max({blacks[0], blacks[1], blacks[2]}) > seen.black + step / 2) {
		return seen;
	}
	Bits  bits {};
	float worst = 1;
	for (uint32_t bit = 0; bit < BITS; bit++) {
		const float light = (strip.Cell(FIRST + bit / 2, bit % 2) - seen.black) / step * 2 - 1; // -1: black, 1: white
		worst             = std::min(worst, std::abs(light));
		bits[bit / 8]     = static_cast<uint8_t>(bits[bit / 8] | (light > 0 ? 1u : 0u) << (7 - bit % 8));
	}
	seen.what  = MarkOf(bits, seen.mark) ? FkatSeen::What::Read : FkatSeen::What::Broken;
	seen.mark  = seen.what == FkatSeen::What::Read ? seen.mark : FkatMark {};
	seen.worst = worst;
	FindBar(place, strip, seen);
	return seen;
}

FkatEdge ReadFkatEdge(const FkatPlace& place, const FkatPixels& pixels, const FkatSeen& strip) {
	FkatEdge edge;
	if (!place.Fits() || pixels.bytes == nullptr) {
		return edge;
	}
	const Strip                               cells(place, pixels, place.Edge());
	std::array<FkatEdge::Part, FKAT_SEGMENTS> says {};
	std::array<bool, FKAT_SEGMENTS>           read {};
	for (uint32_t i = 0; i < FKAT_SEGMENTS; i++) {
		read[i] = ReadSegment(place, cells, i, says[i]);
		edge.read += read[i] ? 1 : 0;
	}
	uint32_t   parts = 0;
	const auto part  = [&](FkatEdge::Part is, float from) {
		if (parts != 0 && edge.parts[std::min<size_t>(parts, edge.parts.size()) - 1].Same(is)) {
			return;
		}
		if (parts < edge.parts.size()) {
			is.from           = from;
			edge.parts[parts] = is;
		}
		parts++;
	};
	float last = 0; // so far down goes what is known of the part before
	if (strip.what == FkatSeen::What::Read && strip.worst >= EDGE_SURE) {
		part({.generated = strip.mark.generated, .shown = static_cast<uint8_t>(strip.mark.shown % FKAT_EDGE_COUNT)}, 0);
		last = 3 * place.Cell() / static_cast<float>(place.height);
	}
	bool     any = false;
	uint32_t next = 0, gap = 0; // the segment after the last part, and the most there are between two of which nothing is known
	for (uint32_t i = 0; i < FKAT_SEGMENTS;) {
		uint32_t end = i + 1;
		while (read[i] && end < FKAT_SEGMENTS && read[end] && says[end].Same(says[i])) {
			end++;
		}
		if (read[i] && end - i >= EDGE_RUN) { // (one alone may be read wrong)
			part(says[i], parts == 0 ? 0 : (last + std::max(last, static_cast<float>(i) / FKAT_SEGMENTS)) / 2);
			last = static_cast<float>(end) / FKAT_SEGMENTS;
			any  = true;
			gap  = std::max(gap, i - next);
			next = end;
		}
		i = end;
	}
	edge.count = any ? std::min<uint32_t>(parts, static_cast<uint32_t>(edge.parts.size())) : 0;
	gap        = std::max(gap, FKAT_SEGMENTS - next);
	const bool worn = edge.read * 2 < FKAT_SEGMENTS || (parts == 1 && gap > EDGE_GAP);
	edge.what       = !any ? FkatEdge::What::Nothing : worn ? FkatEdge::What::Unread : parts > 1 ? FkatEdge::What::Torn : FkatEdge::What::Whole;
	return edge;
}

} // namespace KytyLink
