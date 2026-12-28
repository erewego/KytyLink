#ifndef KYTYLINK_PROTOCOL_TEXT_H_
#define KYTYLINK_PROTOCOL_TEXT_H_

#include <cstddef>
#include <cstdint>
#include <span>

namespace KytyLink {

// Text from the other side into `to`, cut to its size less one, ended by a zero; how long it became. It is UTF-8 without anything
// that could change what stands around it in a log or a list: broken bytes, control characters and marks of direction are left out.
size_t PlainText(std::span<const uint8_t> from, std::span<char> to);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_TEXT_H_
