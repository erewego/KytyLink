#ifndef KYTYLINK_APP_REPORT_CRASHES_H_
#define KYTYLINK_APP_REPORT_CRASHES_H_

#include <cstdint>

namespace KytyLink {

// While `file` (a descriptor; on Windows a handle) is watched, a crash of the program writes a line into it before the system does what it always does.
// -1: none is. One at a time.
void WatchCrashes(intptr_t file);

} // namespace KytyLink

#endif // KYTYLINK_APP_REPORT_CRASHES_H_
