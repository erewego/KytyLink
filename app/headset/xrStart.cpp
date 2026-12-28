#ifdef __ANDROID__
#include <jni.h>
#define XR_USE_PLATFORM_ANDROID
#endif
#include "app/headset/xrStart.h"

#ifdef __ANDROID__
#include <SDL3/SDL_system.h>
#endif

namespace KytyLink {

#ifdef __ANDROID__

namespace {

// The program, and its one activity: both are there for as long as it runs.
struct Place {
	JavaVM* vm       = nullptr;
	jobject activity = nullptr;

	Place() {
		auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
		if (env != nullptr && env->GetJavaVM(&vm) == JNI_OK) {
			auto* const here = static_cast<jobject>(SDL_GetAndroidActivity());
			activity         = here != nullptr ? env->NewGlobalRef(here) : nullptr;
			env->DeleteLocalRef(here);
		}
	}
};

const Place& Here() {
	static const Place PLACE;
	return PLACE;
}

} // namespace

bool TellLoader(XrWay way) {
	PFN_xrVoidFunction found = nullptr;
	if (way == nullptr || XR_FAILED(way(XR_NULL_HANDLE, "xrInitializeLoaderKHR", &found)) || found == nullptr) {
		return false;
	}
	const XrLoaderInitInfoAndroidKHR info {XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR, nullptr, Here().vm, Here().activity};
	return XR_SUCCEEDED(reinterpret_cast<PFN_xrInitializeLoaderKHR>(found)(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&info)));
}

AppPlace PlaceOfApp() {
	static const XrInstanceCreateInfoAndroidKHR INFO {XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR, nullptr, Here().vm, Here().activity};
	return {XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME, &INFO};
}

#else

bool TellLoader(XrWay /*way*/) {
	return true;
}

AppPlace PlaceOfApp() {
	return {};
}

#endif

} // namespace KytyLink
