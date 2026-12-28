#include "protocol/text.h"

#include <algorithm>
#include <array>

namespace KytyLink {

namespace {

// Bytes of the UTF-8 character at the start of `text`, 0: there is none.
size_t ReadCharacter(std::span<const uint8_t> text, uint32_t& character) {
	const uint8_t first = text[0];
	const size_t  size  = first < 0x80 ? 1 : first >= 0xc2 && first < 0xe0 ? 2 : first >= 0xe0 && first < 0xf0 ? 3 : first >= 0xf0 && first < 0xf5 ? 4 : 0;
	if (size == 0 || size > text.size()) {
		return 0;
	}
	character = size == 1 ? first : first & (0x7fu >> size);
	for (size_t i = 1; i < size; i++) {
		if ((text[i] & 0xc0u) != 0x80) {
			return 0;
		}
		character = character << 6u | (text[i] & 0x3fu);
	}
	const bool longer = (size == 3 && character < 0x800) || (size == 4 && character < 0x10000); // than it has to be
	return longer || (character >= 0xd800 && character < 0xe000) || character > 0x10ffff ? 0 : size;
}

bool IsPlain(uint32_t c) {
	const bool control   = c < 0x20 || (c >= 0x7f && c < 0xa0) || c == 0x2028 || c == 0x2029;
	const bool direction = c == 0x61c || c == 0x200e || c == 0x200f || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069);
	return !control && !direction;
}

constexpr size_t MOST_CHARACTERS = 24;
constexpr size_t MOST_DIGITS     = 3;

bool IsLikeDigit(uint32_t c) {
	struct Range {
		uint32_t first, last;
	};
	constexpr std::array RANGES = {Range {0xb2, 0xb3},       Range {0xb9, 0xb9},       Range {0x660, 0x669},     Range {0x6f0, 0x6f9},    Range {0x966, 0x96f},
	                               Range {0x2070, 0x2079},   Range {0x2080, 0x2089},   Range {0x2460, 0x249b},   Range {0x24ea, 0x24ff},  Range {0x2776, 0x2793},
	                               Range {0x3248, 0x325f},   Range {0x32b1, 0x32bf},   Range {0xff10, 0xff19},   Range {0x1d7ce, 0x1d7ff}, Range {0x1f100, 0x1f10c},
	                               Range {0x1fbf0, 0x1fbf9}};
	return std::any_of(RANGES.begin(), RANGES.end(), [&](const Range& r) { return c >= r.first && c <= r.last; });
}

} // namespace

size_t PlainText(std::span<const uint8_t> from, std::span<char> to) {
	size_t size = 0;
	if (to.empty()) {
		return 0;
	}
	while (!from.empty()) {
		uint32_t     character = 0;
		const size_t bytes     = ReadCharacter(from, character);
		if (bytes != 0 && IsPlain(character)) {
			if (size + bytes >= to.size()) {
				break;
			}
			std::copy_n(from.begin(), bytes, to.begin() + static_cast<std::ptrdiff_t>(size));
			size += bytes;
		}
		from = from.subspan(std::max<size_t>(bytes, 1));
	}
	to[size] = '\0';
	return size;
}

size_t StrangersName(std::span<const char> from, std::span<char> to) {
	const auto end  = static_cast<size_t>(std::find(from.begin(), from.end(), '\0') - from.begin());
	size_t     left = PlainText({reinterpret_cast<const uint8_t*>(from.data()), end}, to);
	size_t     size = 0, characters = 0, digits = 0;
	for (size_t at = 0; at < left && characters < MOST_CHARACTERS;) { // in its place: it only becomes shorter
		uint32_t     c     = 0;
		const size_t bytes = ReadCharacter(std::span(reinterpret_cast<const uint8_t*>(to.data()), left).subspan(at), c);
		if (!IsLikeDigit(c) && (c < '0' || c > '9' || digits++ < MOST_DIGITS)) {
			std::copy_n(to.begin() + static_cast<std::ptrdiff_t>(at), bytes, to.begin() + static_cast<std::ptrdiff_t>(size));
			size += bytes;
			characters++;
		}
		at += bytes;
	}
	if (!to.empty()) {
		to[size] = '\0';
	}
	return size;
}

} // namespace KytyLink
