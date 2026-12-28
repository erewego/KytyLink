#include <openxr/openxr.h>

namespace KytyLink {

// (Apart from xrCalls.h, which hides the calls themselves so that nobody takes them past it.)
PFN_xrGetInstanceProcAddr XrLoader() {
	return xrGetInstanceProcAddr;
}

} // namespace KytyLink
