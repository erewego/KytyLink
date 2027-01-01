#include "app/headset/headsetImage.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace KytyLink {

std::vector<int64_t> HeadsetImage::Formats(const XrCalls& calls, XrSession session) {
	uint32_t count = 0;
	calls.EnumerateSwapchainFormats(session, 0, &count, nullptr);
	std::vector<int64_t> all(count);
	if (XR_FAILED(calls.EnumerateSwapchainFormats(session, count, &count, all.data()))) {
		return {};
	}
	return all;
}

std::vector<XrColorSpaceSONY> HeadsetImage::Spaces(const XrCalls& calls, XrSession session, VkFormat format) {
	const XrColorSpacesEnumerateInfoSONY about {XR_TYPE_COLOR_SPACES_ENUMERATE_INFO_SONY, nullptr, format};
	uint32_t                             count = 0;
	if (calls.EnumerateColorSpacesSONY == nullptr || XR_FAILED(calls.EnumerateColorSpacesSONY(session, &about, 0, &count, nullptr))) {
		return {};
	}
	std::vector<XrColorSpaceSONY> all(count);
	if (XR_FAILED(calls.EnumerateColorSpacesSONY(session, &about, count, &count, all.data()))) {
		return {};
	}
	all.resize(std::min<size_t>(count, all.size()));
	return all;
}

VkFormat HeadsetImage::FormatOf(const std::vector<int64_t>& all) {
	// The shaders give light. Of these the first two keep it as fine as a screen does, and the last one finer.
	for (const VkFormat format: {VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R16G16B16A16_SFLOAT}) {
		if (std::ranges::find(all, int64_t {format}) != all.end()) {
			return format;
		}
	}
	return VK_FORMAT_UNDEFINED;
}

XrResult HeadsetImage::Fit(const XrCalls& calls, XrSession session, const Gpu& gpu, VkFormat format, uint32_t width, uint32_t height, uint32_t layers, std::optional<XrColorSpaceSONY> space) {
	if (m_chain != XR_NULL_HANDLE && m_format == format && m_space == space && m_width == width && m_height == height && m_layers == layers) {
		return XR_SUCCESS;
	}
	Release();
	m_calls  = &calls;
	m_device = gpu.Device();
	XrSwapchainCreateInfo info {XR_TYPE_SWAPCHAIN_CREATE_INFO};
	info.usageFlags  = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
	info.format      = format;
	info.sampleCount = 1;
	info.width       = width;
	info.height      = height;
	info.faceCount   = 1;
	info.arraySize   = layers;
	info.mipCount    = 1;
	XrSwapchainCreateInfoColorSpaceSONY as {XR_TYPE_SWAPCHAIN_CREATE_INFO_COLOR_SPACE_SONY};
	if (space) {
		as.colorSpace = *space;
		info.next     = &as;
	}
	uint32_t count   = 0;
	XrResult r       = calls.CreateSwapchain(session, &info, &m_chain);
	if (XR_FAILED(r)) {
		m_chain = XR_NULL_HANDLE;
		return r;
	}
	if (XR_FAILED(r = calls.EnumerateSwapchainImages(m_chain, 0, &count, nullptr))) {
		Release();
		return r;
	}
	m_images.assign(count, {XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR});
	if (XR_FAILED(r = calls.EnumerateSwapchainImages(m_chain, count, &count, reinterpret_cast<XrSwapchainImageBaseHeader*>(m_images.data())))) {
		Release();
		return r;
	}
	m_views.reserve(m_images.size() * layers);
	for (const auto& image: m_images) {
		for (uint32_t layer = 0; layer < layers; layer++) {
			VkImageViewCreateInfo view {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
			view.image            = image.image;
			view.viewType         = VK_IMAGE_VIEW_TYPE_2D;
			view.format           = format;
			view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, layer, 1};
			if (vkCreateImageView(m_device, &view, nullptr, &m_views.emplace_back(VkImageView {VK_NULL_HANDLE})) != VK_SUCCESS) {
				Release();
				return XR_ERROR_OUT_OF_MEMORY;
			}
		}
	}
	m_width  = width;
	m_height = height;
	m_layers = layers;
	m_format = format;
	m_space  = space;
	m_used   = {width, height};
	return XR_SUCCESS;
}

void HeadsetImage::Use(uint32_t width, uint32_t height) {
	m_used = {std::min(width, m_width), std::min(height, m_height)};
}

void HeadsetImage::Release() {
	for (auto* const view: m_views) {
		vkDestroyImageView(m_device, view, nullptr);
	}
	m_views.clear();
	m_images.clear();
	if (m_chain != XR_NULL_HANDLE) {
		m_calls->DestroySwapchain(std::exchange(m_chain, XR_NULL_HANDLE));
	}
	m_width = m_height = m_layers = m_at = 0;
	m_used = m_shown                      = {};
	m_format                              = VK_FORMAT_UNDEFINED;
	m_space.reset();
	m_told = {};
	m_ours = m_ready = m_given = false;
	m_has = m_alike            = 0;
}

void HeadsetImage::Tell(float peak, float frame, float least) {
	const std::array<float, 3> now = {peak, frame, least};
	if (m_chain == XR_NULL_HANDLE || !m_space || m_calls->SetHdrMetadataSONY == nullptr || now == m_told) {
		return;
	}
	XrHdrMetadataSONY about {XR_TYPE_HDR_METADATA_SONY}; // (which colours the display had that it was made on nobody says: 0)
	about.maxLuminance = about.maxContentLightLevel = peak;
	about.minLuminance                              = least;
	about.maxFrameAverageLightLevel                 = frame;
	(void)m_calls->SetHdrMetadataSONY(m_chain, &about); // (a hint: the picture is right without it)
	m_told = now;
}

bool HeadsetImage::Take(XrResult& result) {
	result = XR_SUCCESS;
	if (!m_ours) {
		if (XR_FAILED(result = m_calls->AcquireSwapchainImage(m_chain, nullptr, &m_at))) {
			return false;
		}
		m_ours = true;
	}
	if (!m_ready) {
		const XrSwapchainImageWaitInfo wait {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO, nullptr, MOST_WAIT};
		result  = m_calls->WaitSwapchainImage(m_chain, &wait);
		m_ready = result == XR_SUCCESS; // (XR_TIMEOUT_EXPIRED: it is waited for again the next time)
	}
	return m_ready;
}

XrResult HeadsetImage::Give() {
	m_ours = m_ready = false;
	const XrResult r = m_calls->ReleaseSwapchainImage(m_chain, nullptr);
	m_given          = m_given || XR_SUCCEEDED(r);
	if (XR_SUCCEEDED(r)) {
		m_has |= uint64_t {1} << std::min(m_at, 63u);
		m_alike++;
	}
	m_shown          = XR_SUCCEEDED(r) ? m_used : m_shown;
	return r;
}

XrSwapchainSubImage HeadsetImage::What(uint32_t layer) const {
	return {m_chain, {{0, 0}, {static_cast<int32_t>(m_shown.width), static_cast<int32_t>(m_shown.height)}}, layer};
}

XrSwapchainSubImage HeadsetImage::Part(float left, float top, float right, float bottom) const {
	const auto pixel = [](float at, uint32_t of, bool up) { const float v = at * static_cast<float>(of); return static_cast<int32_t>(up ? std::ceil(v - 0.01f) : std::floor(v + 0.01f)); };
	const int32_t x = pixel(left, m_shown.width, true), y = pixel(top, m_shown.height, true);
	return {m_chain, {{x, y}, {std::max(pixel(right, m_shown.width, false) - x, 1), std::max(pixel(bottom, m_shown.height, false) - y, 1)}}, 0};
}

} // namespace KytyLink
