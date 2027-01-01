#ifndef KYTYLINK_APP_UPDATE_PLACEWINDOWS_H_
#define KYTYLINK_APP_UPDATE_PLACEWINDOWS_H_

#include "app/update/place.h"

#include <filesystem>
#include <memory>

namespace KytyLink {

// `app`: the folder of our .zip, with the program that runs in it.
std::unique_ptr<UpdatePlace> MakeFolderPlace(const std::filesystem::path& app);
// Whether it is one: it has what only our .zip has. And its disk can change several files in one step, which NTFS can; where it cannot there is no safe way for more files than one.
bool IsOurFolder(const std::filesystem::path& app);
bool ChangesAtOnce(const std::filesystem::path& app);

} // namespace KytyLink

#endif // KYTYLINK_APP_UPDATE_PLACEWINDOWS_H_
