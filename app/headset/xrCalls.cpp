#include "app/headset/xrCalls.h"

#include <array>

namespace KytyLink {

namespace {

template <typename Call>
bool Get(XrWay way, XrInstance instance, const char* name, Call& call) {
	PFN_xrVoidFunction found = nullptr;
	call = way != nullptr && XR_SUCCEEDED(way(instance, name, &found)) ? reinterpret_cast<Call>(found) : nullptr;
	return call != nullptr;
}

} // namespace

bool XrCalls::Find(XrWay way) {
	return Get(way, XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties", EnumerateInstanceExtensionProperties) &&
	       Get(way, XR_NULL_HANDLE, "xrCreateInstance", CreateInstance);
}

bool XrCalls::Find(XrWay way, XrInstance instance) {
	bool all = true;
#define KYTYLINK_XR_CALL(name) all = Get(way, instance, "xr" #name, name) && all;
	KYTYLINK_XR_CALLS(KYTYLINK_XR_CALL)
#undef KYTYLINK_XR_CALL
#define KYTYLINK_XR_CALL(name) Get(way, instance, "xr" #name, name);
	KYTYLINK_XR_MAY_CALL(KYTYLINK_XR_CALL)
#undef KYTYLINK_XR_CALL
	return all;
}

std::string XrCalls::Name(XrInstance instance, XrResult result) const {
	std::array<char, XR_MAX_RESULT_STRING_SIZE> text = {};
	if (instance == XR_NULL_HANDLE || ResultToString == nullptr || XR_FAILED(ResultToString(instance, result, text.data()))) {
		return std::to_string(static_cast<int>(result));
	}
	return text.data();
}

} // namespace KytyLink
