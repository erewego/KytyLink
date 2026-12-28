#include "protocol/text.h"

#include <algorithm>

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

} // namespace KytyLink
