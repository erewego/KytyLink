#ifndef KYTYLINK_APP_HEADSET_MODELPICTURE_H_
#define KYTYLINK_APP_HEADSET_MODELPICTURE_H_

#include "app/headset/handModel.h"

#include <cstdint>
#include <span>

namespace KytyLink {

enum class PictureKind : uint8_t { Png, Jpeg, Ktx2, Other };
// By how it begins, whatever its name says.
PictureKind KindOf(std::span<const uint8_t> bytes);

// Unpacks a PNG or a JPEG, by SDL. At most MOST_PICTURE_READ wide and high by its own head, or it is not begun; made smaller, as light, until it is at most `most`, and with all its smaller levels.
// False: it is none, or it is broken.
bool ReadPicture(std::span<const uint8_t> bytes, uint32_t most, HandModel::Picture& picture);

// So many levels, down to 1x1, and bytes for all of them.
uint32_t LevelsOf(uint32_t width, uint32_t height);

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_MODELPICTURE_H_
