#include "app/player/gpuMemory.h"

namespace KytyLink {

VkResult GpuImage::Make(const Gpu& gpu, uint32_t width, uint32_t height, VkFormat format, VkImageUsageFlags usage, uint32_t levels, VkSampleCountFlagBits samples) {
	Release();
	m_device = gpu.Device();
	VkImageCreateInfo image {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
	image.imageType   = VK_IMAGE_TYPE_2D;
	image.format      = format;
	image.extent      = {width, height, 1};
	image.mipLevels   = levels;
	image.arrayLayers = 1;
	image.samples     = samples;
	image.usage       = usage;
	VkResult r        = vkCreateImage(m_device, &image, nullptr, &m_image);
	if (r != VK_SUCCESS) {
		m_image = VK_NULL_HANDLE;
		return r;
	}
	VkMemoryRequirements need;
	vkGetImageMemoryRequirements(m_device, m_image, &need);
	const VkMemoryDedicatedAllocateInfo alone {VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, nullptr, m_image, VK_NULL_HANDLE};
	uint32_t type = (usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT) != 0 ? gpu.MemoryType(need.memoryTypeBits, VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) : UINT32_MAX;
	type          = type != UINT32_MAX ? type : gpu.MemoryType(need.memoryTypeBits, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	const VkMemoryAllocateInfo memory {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &alone, need.size, type};
	VkImageViewCreateInfo view {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
	view.image            = m_image;
	view.viewType         = VK_IMAGE_VIEW_TYPE_2D;
	view.format           = format;
	view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
	if (format == VK_FORMAT_D16_UNORM) { // the only depth that anything here has
		view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
	}
	if ((r = vkAllocateMemory(m_device, &memory, nullptr, &m_memory)) != VK_SUCCESS || (r = vkBindImageMemory(m_device, m_image, m_memory, 0)) != VK_SUCCESS ||
	    (r = vkCreateImageView(m_device, &view, nullptr, &m_view)) != VK_SUCCESS) {
		Release();
		return r;
	}
	m_width  = width;
	m_height = height;
	m_format = format;
	return VK_SUCCESS;
}

void GpuImage::Release() {
	if (m_image != VK_NULL_HANDLE) {
		vkDestroyImageView(m_device, m_view, nullptr);
		vkDestroyImage(m_device, m_image, nullptr);
		vkFreeMemory(m_device, m_memory, nullptr);
	}
	m_view   = VK_NULL_HANDLE;
	m_image  = VK_NULL_HANDLE;
	m_memory = VK_NULL_HANDLE;
	m_width  = 0;
	m_height = 0;
	m_format = VK_FORMAT_UNDEFINED;
}

VkResult GpuBuffer::AtLeast(const Gpu& gpu, VkDeviceSize bytes, VkBufferUsageFlags usage, bool read_back) {
	if (bytes <= m_size) {
		return VK_SUCCESS;
	}
	Release();
	m_device = gpu.Device();
	VkBufferCreateInfo buffer {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
	buffer.size  = bytes;
	buffer.usage = usage;
	VkResult r   = vkCreateBuffer(m_device, &buffer, nullptr, &m_buffer);
	if (r != VK_SUCCESS) {
		m_buffer = VK_NULL_HANDLE;
		return r;
	}
	VkMemoryRequirements need;
	vkGetBufferMemoryRequirements(m_device, m_buffer, &need);
	const VkMemoryAllocateInfo memory {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, need.size,
	                                   gpu.MemoryType(need.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
	                                                  read_back ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : 0)};
	void*                      there = nullptr;
	if ((r = vkAllocateMemory(m_device, &memory, nullptr, &m_memory)) != VK_SUCCESS || (r = vkBindBufferMemory(m_device, m_buffer, m_memory, 0)) != VK_SUCCESS ||
	    (r = vkMapMemory(m_device, m_memory, 0, VK_WHOLE_SIZE, 0, &there)) != VK_SUCCESS) {
		Release();
		return r;
	}
	m_bytes = static_cast<uint8_t*>(there);
	m_size  = bytes;
	return VK_SUCCESS;
}

void GpuBuffer::Release() {
	if (m_buffer != VK_NULL_HANDLE) {
		vkDestroyBuffer(m_device, m_buffer, nullptr);
		vkFreeMemory(m_device, m_memory, nullptr);
	}
	m_buffer = VK_NULL_HANDLE;
	m_memory = VK_NULL_HANDLE;
	m_bytes  = nullptr;
	m_size   = 0;
}

void Barrier(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to, uint32_t layers) {
	VkImageMemoryBarrier2 barrier {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
	barrier.srcStageMask        = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	barrier.srcAccessMask       = VK_ACCESS_2_MEMORY_WRITE_BIT;
	barrier.dstStageMask        = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	barrier.dstAccessMask       = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
	barrier.oldLayout           = from;
	barrier.newLayout           = to;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image               = image;
	barrier.subresourceRange    = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layers};
	VkDependencyInfo all {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
	all.imageMemoryBarrierCount = 1;
	all.pImageMemoryBarriers    = &barrier;
	vkCmdPipelineBarrier2(commands, &all);
}

} // namespace KytyLink
