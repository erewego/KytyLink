#include "protocol/frameMark.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace KytyLink {

namespace {

constexpr uint32_t BITS       = 88;
constexpr uint32_t FIRST      = 3; // the column of the first bits: one of black, and two that say where it begins
constexpr float    LEAST_STEP = 0.15f; // from black to white, below which there is nothing
constexpr float    BRIGHT     = 0.3f;  // of the bar: more than this part of the way from black to white
static_assert(FIRST + BITS / 2 + 1 == MARK_COLUMNS);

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

Bits BitsOf(const PictureMark& m) {
	Bits bits {};
	Row  row(bits);
	row.Put(0, 1); // another form of it would have a one here
	row.Put(m.generated ? 1 : 0, 1);
	row.Put(m.frame, MARK_FRAME_BITS);
	row.Put(std::min<uint32_t>(m.before, 15), 4);
	row.Put(m.phase, 8);
	row.Put(m.shown, 8);
	row.Put(m.at_us, 32);
	row.Put(Sum(bits), 16);
	return bits;
}

bool MarkOf(Bits& bits, PictureMark& m) {
	Row        row(bits);
	const bool other = row.Take(1) != 0;
	m.generated      = row.Take(1) != 0;
	m.frame          = row.Take(MARK_FRAME_BITS);
	m.before         = static_cast<uint8_t>(row.Take(4));
	m.phase          = static_cast<uint8_t>(row.Take(8));
	m.shown          = static_cast<uint8_t>(row.Take(8));
	m.at_us          = row.Take(32);
	return !other && row.Take(16) == Sum(bits);
}
static_assert(1 + 1 + MARK_FRAME_BITS + 4 + 8 + 8 + 32 + 16 == BITS);

class Strip {
public:
	Strip(const MarkPlace& place, const MarkPixels& pixels): m_place(place), m_pixels(pixels), m_whole(place.Whole()) {}

	// The middle half of a cell each way, for its edges are washed out.
	[[nodiscard]] float Cell(uint32_t column, uint32_t row) const {
		return Mean(static_cast<float>(column) + 0.25f, static_cast<float>(row) + 0.25f, 0.5f, 0.5f);
	}
	[[nodiscard]] float Mean(float column, float row, float columns, float rows) const {
		const auto a   = m_place.Cells(column, row, columns, rows);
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
	[[nodiscard]] const MarkPlace::Area& Whole() const { return m_whole; }

private:
	const MarkPlace&      m_place;
	const MarkPixels&     m_pixels;
	const MarkPlace::Area m_whole;
};

void FindBar(const MarkPlace& place, const Strip& strip, MarkSeen& seen) {
	const auto  row  = place.Cells(1, 3.25f, MARK_COLUMNS - 2, 0.5f);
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

} // namespace

MarkPlace::Area MarkPlace::Cells(float column, float row, float columns, float rows) const {
	const float cell = Cell(), left = std::floor((static_cast<float>(width) - cell * static_cast<float>(MARK_COLUMNS)) / 2);
	const auto  place = [&](float from, float cells) { return static_cast<uint32_t>(std::lround(from + cells * cell)); };
	Area        a {.x = place(left, column), .y = place(0, row)};
	a.width  = std::max(place(left, column + columns), a.x + 1) - a.x;
	a.height = std::max(place(0, row + rows), a.y + 1) - a.y;
	return a;
}

size_t MarkBlocks(const MarkPlace& place, const PictureMark& mark, std::span<MarkPlace::Area, MARK_AREAS> white) {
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
static_assert(1 + 2 * (BITS / 4) <= MARK_AREAS);

float MarkBarAt(uint32_t at_us) {
	return MARK_BAR_FROM + (MARK_BAR_TO - MARK_BAR_FROM) * static_cast<float>(at_us % MARK_BAR_US) / static_cast<float>(MARK_BAR_US);
}

MarkPlace::Area MarkBar(const MarkPlace& place, uint32_t at_us) {
	return place.Cells(MarkBarAt(at_us) - MARK_BAR / 2, 3, MARK_BAR, 1);
}

MarkSeen ReadFrameMark(const MarkPlace& place, const MarkPixels& pixels) {
	MarkSeen seen;
	if (!place.Fits() || pixels.bytes == nullptr) {
		return seen;
	}
	const Strip strip(place, pixels);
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
	seen.what  = MarkOf(bits, seen.mark) ? MarkSeen::What::Mark : MarkSeen::What::Broken;
	seen.mark  = seen.what == MarkSeen::What::Mark ? seen.mark : PictureMark {};
	seen.worst = worst;
	FindBar(place, strip, seen);
	return seen;
}

} // namespace KytyLink
