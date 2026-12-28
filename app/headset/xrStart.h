#ifndef KYTYLINK_APP_HEADSET_XRSTART_H_
#define KYTYLINK_APP_HEADSET_XRSTART_H_

#include "app/headset/xrCalls.h"

namespace KytyLink {

// What OpenXR's loader has to be told before anything is asked of it: nothing, but for Android, where it cannot know which app it is in. False: it did not take
// it.
bool TellLoader(XrWay way);

// The same for the runtime: an extension to ask for, and what goes with it into XrInstanceCreateInfo::next. Null: nothing.
struct AppPlace {
	const char* extension = nullptr;
	const void* next      = nullptr;
};
AppPlace PlaceOfApp();

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_XRSTART_H_
