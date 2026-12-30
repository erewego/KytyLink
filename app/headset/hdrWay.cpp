#include "app/headset/hdrWay.h"

#include <algorithm>

namespace KytyLink {

namespace {
constexpr uint32_t MOST_TRIES = 3;
constexpr uint64_t REST_US    = 1000000;
} // namespace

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

void HdrWay::Failed(XrResult result, const std::string& name, uint64_t now_us) {
	const bool lasts = result == XR_ERROR_VALIDATION_FAILURE || result == XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED || result == XR_ERROR_FEATURE_UNSUPPORTED;
	m_refused        = lasts || ++m_failed >= MOST_TRIES;
	m_again_at       = now_us + REST_US;
	m_says           = m_refused ? "the headset offered it and then refused it (" + name + "): shown without" : "no image for it (" + name + "): shown without for now";
}

void HdrWay::NotDrawn() {
	m_drawn = false;
	m_says  = "the headset offers it, but the graphics card does not draw into such images: shown without";
}

} // namespace KytyLink
