#include "app/player/swapchain.h"

#include "app/player/hdrScreen.h"

#include <SDL3/SDL_video.h>

#include <algorithm>
#include <array>

namespace KytyLink {

namespace {
constexpr uint64_t FREE_NS  = 100000000; // a hidden window may get no image at all
constexpr uint64_t SHOWN_NS = 50000000;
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
	VkResult r        = vkCreateSwapchainKHR(m_gpu->Device(), &info, nullptr, &m_swapchain);
	vkDestroySwapchainKHR(m_gpu->Device(), old, nullptr);
	if (r != VK_SUCCESS) {
		m_swapchain = VK_NULL_HANDLE;
		return r;
	}
	m_number = 0;
	count    = 0;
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
	VkPresentInfoKHR     info {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, m_gpu->KnowsWhenShown() ? &id : nullptr};
	info.waitSemaphoreCount = 1;
	info.pWaitSemaphores    = &m_images[m_index].drawn;
	info.swapchainCount     = 1;
	info.pSwapchains        = &m_swapchain;
	info.pImageIndices      = &m_index;
	const VkResult r        = vkQueuePresentKHR(m_gpu->Queue(), &info);
	if (r == VK_SUBOPTIMAL_KHR || r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) {
		m_stale = true;
		return VK_SUCCESS;
	}
	return r;
}

void Swapchain::WaitUntilShown() const {
	if (m_mode == VK_PRESENT_MODE_FIFO_KHR && m_gpu->KnowsWhenShown() && m_swapchain != VK_NULL_HANDLE && m_number != 0 && !m_stale) {
		vkWaitForPresentKHR(m_gpu->Device(), m_swapchain, m_number, SHOWN_NS);
	}
}

} // namespace KytyLink
