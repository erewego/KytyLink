#ifndef KYTYLINK_APP_UPDATE_PLACELINUX_H_
#define KYTYLINK_APP_UPDATE_PLACELINUX_H_

#include "app/update/place.h"

#include <filesystem>
#include <memory>

namespace KytyLink {

// `image`: the .AppImage that this program runs from, without links in its path. The new one comes under the same name, because Steam's entry and the player's menu lead to that.
std::unique_ptr<UpdatePlace> MakeImagePlace(const std::filesystem::path& image);
// `own`: the app's folder, where packages/frame/install.sh has put this program into `own`/app.
std::unique_ptr<UpdatePlace> MakeFramePlace(const std::filesystem::path& own);

// Of the image that `program` runs from, by what its runtime has set; empty: it runs from none.
std::filesystem::path ImageOf(const std::filesystem::path& program, const char* image, const char* mounted);

} // namespace KytyLink

#endif // KYTYLINK_APP_UPDATE_PLACELINUX_H_
