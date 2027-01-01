#ifndef KYTYLINK_APP_REPORT_CRASHES_H_
#define KYTYLINK_APP_REPORT_CRASHES_H_

#include <cstdint>

namespace KytyLink {

// Begins the line that says that the program was asked to end. What breaks after it is no crash for the player.
inline constexpr const char* ASKED_TO_END = "asked to end: ";

// While `file` (a descriptor; on Windows a handle) is watched, a crash of the program writes a line into it before the system does what it always does.
// -1: none is. One at a time. The same when something else than the program itself ends it by exit(), as Xlib does when the screen has gone: that is written as ASKED_TO_END.
void WatchCrashes(intptr_t file);
// From now on `to` in place of `from`. False: the program has broken, and has written or is writing into `from`: that is to stay as it is.
bool MoveCrashes(intptr_t from, intptr_t to);

} // namespace KytyLink

#endif // KYTYLINK_APP_REPORT_CRASHES_H_
