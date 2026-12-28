#ifndef KYTYLINK_PROTOCOL_TEXT_H_
#define KYTYLINK_PROTOCOL_TEXT_H_

#include <cstddef>
#include <cstdint>
#include <span>

namespace KytyLink {

// Text from the other side into `to`, cut to its size less one, ended by a zero; how long it became. It is UTF-8 without anything
// that could change what stands around it in a log or a list: broken bytes, control characters and marks of direction are left out.
size_t PlainText(std::span<const uint8_t> from, std::span<char> to);

// What one who is not paired calls himself, for a place where a code is shown or typed: else he puts a code there that he knows, and somebody types that one.
// PlainText, of it 24 characters at most and no more than three digits, wherever they stand, so there is never one of six. What only looks like a digit is left
// out. It does not help against numbers in words: the code has to stand apart from the name, and look different.
size_t StrangersName(std::span<const char> from, std::span<char> to);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_TEXT_H_
