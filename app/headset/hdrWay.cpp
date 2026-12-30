#include "app/headset/hdrWay.h"

#include <algorithm>

namespace KytyLink {

void HdrWay::Look(const XrCalls& calls, XrSession session, bool has_extension, const std::vector<int64_t>& formats) {
	*this = {};
	if (!has_extension || calls.EnumerateColorSpacesSONY == nullptr) {
		m_says = "none: the headset's software has no " XR_SONY_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME;
		return;
	}
	// (As small as the images are without HDR, or finer and twice as large.)
	for (const VkFormat format: {VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_R16G16B16A16_SFLOAT}) {
		const auto spaces = std::ranges::find(formats, int64_t {format}) != formats.end() ? HeadsetImage::Spaces(calls, session, format) : std::vector<XrColorSpaceSONY> {};
		if (std::ranges::find(spaces, SPACE) != spaces.end()) {
			m_format = format;
			m_says   = "the headset takes images of kind " + std::to_string(static_cast<int>(format)) + " in BT.2020 with PQ";
			return;
		}
	}
	m_says = "none: the headset takes no image in BT.2020 with PQ";
}

void HdrWay::Refuse(const std::string& why) {
	m_refused = true;
	m_says    = "the headset offered it and then refused it (" + why + "): shown without";
}

} // namespace KytyLink
