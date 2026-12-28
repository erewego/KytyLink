#include "app/player/swapchain.h"

#include "app/player/hdrScreen.h"
#include "transport/sleeper.h"

#include <SDL3/SDL_video.h>

#include <algorithm>
#include <array>

namespace KytyLink {

namespace {
constexpr uint64_t FREE_NS  = 100000000; // a hidden window may get no image at all
constexpr uint64_t SHOWN_NS = 50000000;
constexpr uint64_t SET_AGAIN_US = 10000000; // no two clocks run alike
} // namespace

void Swapchain::Drop() {
	if (m_gpu == nullptr || m_gpu->Device() == VK_NULL_HANDLE) {
		return;
	}
	if (m_given) { // an image that nothing was drawn on: its semaphore is still to come, and only after that it may go
		const VkSemaphoreSubmitInfo wait {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, nullptr, m_acquired, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0};
		VkSubmitInfo2               submit {VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
		submit.waitSemaphoreInfoCount = 1;
		submit.pWaitSemaphoreInfos    = &wait;
		vkQueueSubmit2(m_gpu->Queue(), 1, &submit, VK_NULL_HANDLE);
		m_given = false;
	}
	vkDeviceWaitIdle(m_gpu->Device());
	for (const auto& shown: m_images) {
		vkDestroyImageView(m_gpu->Device(), shown.view, nullptr);
		vkDestroySemaphore(m_gpu->Device(), shown.drawn, nullptr);
	}
	m_images.clear();
	vkDestroySemaphore(m_gpu->Device(), m_acquired, nullptr);
	m_acquired = VK_NULL_HANDLE;
	m_index    = 0;
}

void Swapchain::End() {
	Drop();
	if (m_swapchain != VK_NULL_HANDLE) {
		vkDestroySwapchainKHR(m_gpu->Device(), m_swapchain, nullptr);
		m_swapchain = VK_NULL_HANDLE;
	}
	m_format = VK_FORMAT_UNDEFINED;
	m_size   = {};
	m_stale  = true;
	m_number = 0;
}

bool Swapchain::Fit(const Wish& wish, VkResult& result) {
	result = VK_SUCCESS;
	if ((SDL_GetWindowFlags(m_window) & SDL_WINDOW_MINIMIZED) != 0) {
		return false;
	}
	VkSurfaceCapabilitiesKHR can;
	result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_gpu->Physical(), m_gpu->Surface(), &can);
	if (result == VK_ERROR_SURFACE_LOST_KHR) {
		End();
		if (!m_gpu->RemakeSurface()) {
			return false;
		}
		result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_gpu->Physical(), m_gpu->Surface(), &can);
	}
	if (result != VK_SUCCESS) {
		return false;
	}
	VkExtent2D size = can.currentExtent;
	if (size.width == UINT32_MAX) { // the window is as large as its pictures
		int width  = 0;
		int height = 0;
		SDL_GetWindowSizeInPixels(m_window, &width, &height);
		size = {std::clamp(static_cast<uint32_t>(std::max(width, 0)), can.minImageExtent.width, can.maxImageExtent.width),
		        std::clamp(static_cast<uint32_t>(std::max(height, 0)), can.minImageExtent.height, can.maxImageExtent.height)};
	}
	if (size.width == 0 || size.height == 0) {
		return false;
	}
	if (m_stale || size.width != m_size.width || size.height != m_size.height || wish != m_wish) {
		result = Make(wish, can, size);
	}
	return result == VK_SUCCESS;
}

VkResult Swapchain::Make(const Wish& wish, const VkSurfaceCapabilitiesKHR& can, VkExtent2D size) {
	Drop();
	m_stale        = true;
	uint32_t count = 0;
	vkGetPhysicalDeviceSurfaceFormatsKHR(m_gpu->Physical(), m_gpu->Surface(), &count, nullptr);
	std::vector<VkSurfaceFormatKHR> formats(count);
	vkGetPhysicalDeviceSurfaceFormatsKHR(m_gpu->Physical(), m_gpu->Surface(), &count, formats.data());
	formats.resize(count);
	uint32_t mode_count = 0;
	vkGetPhysicalDeviceSurfacePresentModesKHR(m_gpu->Physical(), m_gpu->Surface(), &mode_count, nullptr);
	std::vector<VkPresentModeKHR> modes(mode_count);
	vkGetPhysicalDeviceSurfacePresentModesKHR(m_gpu->Physical(), m_gpu->Surface(), &mode_count, modes.data());
	modes.resize(mode_count);

	// The picture's numbers go to the screen as they are, so none of the formats that take light and make the numbers themselves.
	constexpr std::array SDR {VkSurfaceFormatKHR {VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR},
	                          VkSurfaceFormatKHR {VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}};
	constexpr std::array HDR {VkSurfaceFormatKHR {VK_FORMAT_A2B10G10R10_UNORM_PACK32, HdrScreen::SPACE},
	                          VkSurfaceFormatKHR {VK_FORMAT_A2R10G10B10_UNORM_PACK32, HdrScreen::SPACE}};
	VkSurfaceFormatKHR   format {};
	for (const auto& like: wish.hdr ? HDR : SDR) {
		if (format.format == VK_FORMAT_UNDEFINED &&
		    std::any_of(formats.begin(), formats.end(), [&](const auto& f) { return f.format == like.format && f.colorSpace == like.colorSpace; })) {
			format = like;
		}
	}
	if (format.format == VK_FORMAT_UNDEFINED) {
		return VK_ERROR_FORMAT_NOT_SUPPORTED;
	}
	const auto there = [&](VkPresentModeKHR mode) { return std::find(modes.begin(), modes.end(), mode) != modes.end(); };
	m_mode = VK_PRESENT_MODE_FIFO_KHR; // the only one that is always there. WaitUntilShown keeps the row short
	if (wish.showing == Showing::AtOnce && there(VK_PRESENT_MODE_IMMEDIATE_KHR)) {
		m_mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
	} else if (wish.showing != Showing::InOrder && there(VK_PRESENT_MODE_MAILBOX_KHR)) {
		m_mode = VK_PRESENT_MODE_MAILBOX_KHR;
	}
	const uint32_t most  = can.maxImageCount != 0 ? can.maxImageCount : UINT32_MAX;
	const uint32_t least = m_mode == VK_PRESENT_MODE_FIFO_KHR ? can.minImageCount : std::max(can.minImageCount, 3u);
	m_can_copy           = wish.copies && (can.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;

	const VkSwapchainKHR     old = m_swapchain;
	VkSwapchainCreateInfoKHR info {VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
	info.surface          = m_gpu->Surface();
	info.minImageCount    = std::min(least, most);
	info.imageFormat      = format.format;
	info.imageColorSpace  = format.colorSpace;
	info.imageExtent      = size;
	info.imageArrayLayers = 1;
	info.imageUsage       = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	if (m_can_copy) {
		info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	}
	info.preTransform     = can.currentTransform;
	info.compositeAlpha =
	    (can.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) != 0 ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
	info.presentMode  = m_mode;
	info.clipped      = VK_TRUE;
	info.oldSwapchain = old;
	m_times           = CanSay();
	info.flags        = m_times ? VK_SWAPCHAIN_CREATE_PRESENT_TIMING_BIT_EXT | VK_SWAPCHAIN_CREATE_PRESENT_ID_2_BIT_KHR : 0;
	VkResult r        = vkCreateSwapchainKHR(m_gpu->Device(), &info, nullptr, &m_swapchain);
	vkDestroySwapchainKHR(m_gpu->Device(), old, nullptr);
	if (r != VK_SUCCESS && m_times) { // whatever it was: the picture matters more than when it was seen
		NoTimes();
		info.flags        = 0;
		info.oldSwapchain = VK_NULL_HANDLE;
		r                 = vkCreateSwapchainKHR(m_gpu->Device(), &info, nullptr, &m_swapchain);
	}
	if (r != VK_SUCCESS) {
		m_swapchain = VK_NULL_HANDLE;
		return r;
	}
	m_number = 0;
	FollowTimes();
	count = 0;
	vkGetSwapchainImagesKHR(m_gpu->Device(), m_swapchain, &count, nullptr);
	std::vector<VkImage> images(count);
	if ((r = vkGetSwapchainImagesKHR(m_gpu->Device(), m_swapchain, &count, images.data())) != VK_SUCCESS) {
		return r;
	}
	const VkSemaphoreCreateInfo semaphore {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
	for (auto* const image: images) {
		auto& shown = m_images.emplace_back();
		shown.image = image;
		VkImageViewCreateInfo view {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
		view.image            = image;
		view.viewType         = VK_IMAGE_VIEW_TYPE_2D;
		view.format           = format.format;
		view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
		if ((r = vkCreateImageView(m_gpu->Device(), &view, nullptr, &shown.view)) != VK_SUCCESS ||
		    (r = vkCreateSemaphore(m_gpu->Device(), &semaphore, nullptr, &shown.drawn)) != VK_SUCCESS) {
			return r;
		}
	}
	if ((r = vkCreateSemaphore(m_gpu->Device(), &semaphore, nullptr, &m_acquired)) != VK_SUCCESS) {
		return r;
	}
	m_told.reset();
	m_made++;
	m_wish   = wish;
	m_format = format.format;
	m_size   = size;
	m_stale  = false;
	return VK_SUCCESS;
}

bool Swapchain::Tell(const std::optional<ScreenLight>& light) {
	if (light == m_told || !m_wish.hdr || !m_gpu->TellsLight() || m_swapchain == VK_NULL_HANDLE) {
		return true;
	}
	if (light) {
		const VkHdrMetadataEXT metadata = HdrScreen::Metadata(*light);
		vkSetHdrMetadataEXT(m_gpu->Device(), 1, &m_swapchain, &metadata);
		m_told = light;
		return true;
	}
	m_stale = true;
	return false;
}

bool Swapchain::Acquire(VkResult& result) {
	result = vkAcquireNextImageKHR(m_gpu->Device(), m_swapchain, FREE_NS, m_acquired, VK_NULL_HANDLE, &m_index);
	switch (result) {
		case VK_SUBOPTIMAL_KHR: m_stale = true; [[fallthrough]]; // good for this one
		case VK_SUCCESS:
			result  = VK_SUCCESS;
			m_given = true;
			return true;
		case VK_ERROR_OUT_OF_DATE_KHR:
		case VK_ERROR_SURFACE_LOST_KHR:
			m_stale = true;
			result  = VK_SUCCESS;
			return false;
		default: return false; // among them VK_TIMEOUT
	}
}

VkResult Swapchain::Present() {
	m_number++;
	const VkPresentIdKHR id {VK_STRUCTURE_TYPE_PRESENT_ID_KHR, nullptr, 1, &m_number};
	const VkPresentId2KHR id_2 {VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR, m_gpu->KnowsWhenShown() ? &id : nullptr, 1, &m_number};
	VkPresentTimingInfoEXT when {VK_STRUCTURE_TYPE_PRESENT_TIMING_INFO_EXT};
	when.timeDomainId        = m_clock;
	when.presentStageQueries = VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_OUT_BIT_EXT;
	const VkPresentTimingsInfoEXT times {VK_STRUCTURE_TYPE_PRESENT_TIMINGS_INFO_EXT, &id_2, 1, &when};
	const bool                    asks = m_times && m_asked < MOST_TIMES; // one more than it has room for, and it does not show it
	m_asked += asks ? 1 : 0;
	const void* const with = asks ? static_cast<const void*>(&times) : m_gpu->KnowsWhenShown() ? &id : nullptr;
	VkPresentInfoKHR  info {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, with};
	info.waitSemaphoreCount = 1;
	info.pWaitSemaphores    = &m_images[m_index].drawn;
	info.swapchainCount     = 1;
	info.pSwapchains        = &m_swapchain;
	info.pImageIndices      = &m_index;
	const VkResult r        = vkQueuePresentKHR(m_gpu->Queue(), &info);
	if (r == VK_ERROR_PRESENT_TIMING_QUEUE_FULL_EXT) { // (it has room for as many as are out)
		NoTimes();
		m_stale = true;
		return VK_SUCCESS;
	}
	if (r == VK_SUBOPTIMAL_KHR || r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) {
		m_stale = true;
		return VK_SUCCESS;
	}
	return r;
}

const char* Swapchain::InWords() const {
	switch (m_mode) {
		case VK_PRESENT_MODE_MAILBOX_KHR: return "the newest one at each refresh";
		case VK_PRESENT_MODE_IMMEDIATE_KHR: return "at once";
		default: return "one after the other";
	}
}

// Whether the driver says of this window's pictures when they were seen.
bool Swapchain::CanSay() const {
	if (!m_gpu->SaysWhenSeen() || m_no_times) {
		return false;
	}
	VkPresentTimingSurfaceCapabilitiesEXT times {VK_STRUCTURE_TYPE_PRESENT_TIMING_SURFACE_CAPABILITIES_EXT};
	VkSurfaceCapabilitiesPresentId2KHR    ids {VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_PRESENT_ID_2_KHR, &times};
	VkSurfaceCapabilities2KHR             can {VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR, &ids};
	const VkPhysicalDeviceSurfaceInfo2KHR of {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR, nullptr, m_gpu->Surface()};
	return vkGetPhysicalDeviceSurfaceCapabilities2KHR(m_gpu->Physical(), &of, &can) == VK_SUCCESS && ids.presentId2Supported == VK_TRUE && times.presentTimingSupported == VK_TRUE &&
	       (times.presentStageQueries & VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_OUT_BIT_EXT) != 0;
}

// How far the clock on which the times are told is from ours.
bool Swapchain::SetClock() {
	const VkSwapchainCalibratedTimestampInfoEXT which {VK_STRUCTURE_TYPE_SWAPCHAIN_CALIBRATED_TIMESTAMP_INFO_EXT, nullptr, m_swapchain, VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_OUT_BIT_EXT, m_clock};
	const bool                         own = m_domain == VK_TIME_DOMAIN_PRESENT_STAGE_LOCAL_EXT || m_domain == VK_TIME_DOMAIN_SWAPCHAIN_LOCAL_EXT;
	const VkCalibratedTimestampInfoKHR info {VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_KHR, own ? &which : nullptr, m_domain};
	uint64_t                           at = 0, off = 0;
	const uint64_t                     before = NowUs();
	const VkResult                     r      = vkGetCalibratedTimestampsKHR(m_gpu->Device(), 1, &info, &at, &off);
	m_set_at                                  = NowUs();
	m_apart_ns                                = static_cast<int64_t>(at) - static_cast<int64_t>((before + m_set_at) / 2 * 1000);
	return r == VK_SUCCESS;
}

// For new images: room for the times, and the clock they are told on.
void Swapchain::FollowTimes() {
	m_asked = m_seen_count = m_seen_next = 0;
	if (!m_times) {
		return;
	}
	m_clock = 0;
	VkSwapchainTimeDomainPropertiesEXT clocks {VK_STRUCTURE_TYPE_SWAPCHAIN_TIME_DOMAIN_PROPERTIES_EXT, nullptr, 1, &m_domain, &m_clock}; // the first will do
	const VkResult r = vkGetSwapchainTimeDomainPropertiesEXT(m_gpu->Device(), m_swapchain, &clocks, nullptr);
	m_times          = (r == VK_SUCCESS || r == VK_INCOMPLETE) && clocks.timeDomainCount != 0 && SetClock() &&
	          vkSetSwapchainPresentTimingQueueSizeEXT(m_gpu->Device(), m_swapchain, MOST_TIMES) == VK_SUCCESS;
}

bool Swapchain::TakeSeen(Seen& seen) {
	if (m_seen_next == m_seen_count && m_asked != 0) {
		if (NowUs() - m_set_at > SET_AGAIN_US && !SetClock()) {
			NoTimes();
			return false;
		}
		std::array<VkPresentStageTimeEXT, MOST_TIMES>       stages = {};
		std::array<VkPastPresentationTimingEXT, MOST_TIMES> all    = {};
		for (size_t i = 0; i < all.size(); i++) {
			all[i].sType             = VK_STRUCTURE_TYPE_PAST_PRESENTATION_TIMING_EXT;
			all[i].presentStageCount = 1;
			all[i].pPresentStages    = &stages[i];
		}
		const VkPastPresentationTimingInfoEXT of {VK_STRUCTURE_TYPE_PAST_PRESENTATION_TIMING_INFO_EXT, nullptr, 0, m_swapchain};
		VkPastPresentationTimingPropertiesEXT past {VK_STRUCTURE_TYPE_PAST_PRESENTATION_TIMING_PROPERTIES_EXT};
		past.presentationTimingCount = MOST_TIMES;
		past.pPresentationTimings    = all.data();
		const VkResult r             = vkGetPastPresentationTimingEXT(m_gpu->Device(), &of, &past);
		m_seen_count                 = r == VK_SUCCESS || r == VK_INCOMPLETE ? std::min(past.presentationTimingCount, MOST_TIMES) : 0;
		m_seen_next                  = 0;
		for (uint32_t i = 0; i < m_seen_count; i++) {
			const uint64_t at = all[i].presentStageCount != 0 ? stages[i].time : 0;
			m_seen[i]         = {all[i].presentId, at != 0 ? static_cast<uint64_t>(static_cast<int64_t>(at) - m_apart_ns) / 1000 : 0};
			m_asked           = static_cast<uint32_t>(std::min<uint64_t>(m_asked - 1, m_number - std::min(m_number, all[i].presentId))); // (they come in order)
		}
	}
	if (m_seen_next == m_seen_count) {
		return false;
	}
	seen = m_seen[m_seen_next++];
	return true;
}

void Swapchain::WaitUntilShown() const {
	if (m_mode == VK_PRESENT_MODE_FIFO_KHR && m_gpu->KnowsWhenShown() && m_swapchain != VK_NULL_HANDLE && m_number != 0 && !m_stale) {
		vkWaitForPresentKHR(m_gpu->Device(), m_swapchain, m_number, SHOWN_NS);
	}
}

} // namespace KytyLink
