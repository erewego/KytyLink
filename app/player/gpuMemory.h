#ifndef KYTYLINK_APP_PLAYER_GPUMEMORY_H_
#define KYTYLINK_APP_PLAYER_GPUMEMORY_H_

#include "app/player/gpu.h"

#include <cstdint>
#include <span>

namespace KytyLink {

// An image, with memory of its own: there are few of them, and each is as large as a picture. Give it back only when no frame uses it.
class GpuImage {
public:
	GpuImage() = default;
	~GpuImage() { Release(); }
	GpuImage(const GpuImage&)            = delete;
	GpuImage& operator=(const GpuImage&) = delete;

	// What was there goes first. Anything but VK_SUCCESS: there is none now. With VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT it has no memory at all on a card that can do without.
	VkResult Make(const Gpu& gpu, uint32_t width, uint32_t height, VkFormat format, VkImageUsageFlags usage, uint32_t levels = 1, VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT);
	void     Release();

	[[nodiscard]] bool        Is() const { return m_image != VK_NULL_HANDLE; }
	[[nodiscard]] VkImage     Image() const { return m_image; }
	[[nodiscard]] VkImageView View() const { return m_view; }
	[[nodiscard]] uint32_t    Width() const { return m_width; }
	[[nodiscard]] uint32_t    Height() const { return m_height; }
	[[nodiscard]] VkFormat    Format() const { return m_format; }

private:
	VkDevice       m_device = VK_NULL_HANDLE;
	VkImage        m_image  = VK_NULL_HANDLE;
	VkDeviceMemory m_memory = VK_NULL_HANDLE;
	VkImageView    m_view   = VK_NULL_HANDLE;
	uint32_t       m_width  = 0;
	uint32_t       m_height = 0;
	VkFormat       m_format = VK_FORMAT_UNDEFINED;
};

// Memory that both the processor and the card see, all the time.
class GpuBuffer {
public:
	GpuBuffer() = default;
	~GpuBuffer() { Release(); }
	GpuBuffer(const GpuBuffer&)            = delete;
	GpuBuffer& operator=(const GpuBuffer&) = delete;

	// Larger only when it has to be; then what was in it is lost. `read_back`: the processor reads it.
	VkResult AtLeast(const Gpu& gpu, VkDeviceSize bytes, VkBufferUsageFlags usage, bool read_back = false);
	void     Release();

	[[nodiscard]] VkBuffer           Buffer() const { return m_buffer; }
	[[nodiscard]] std::span<uint8_t> Bytes() const { return {m_bytes, static_cast<size_t>(m_size)}; }

private:
	VkDevice       m_device = VK_NULL_HANDLE;
	VkBuffer       m_buffer = VK_NULL_HANDLE;
	VkDeviceMemory m_memory = VK_NULL_HANDLE;
	uint8_t*       m_bytes  = nullptr;
	VkDeviceSize   m_size   = 0;
};

// All before it is done and seen by all after it: there are a handful of them in a frame, and each has to wait for just about everything.
void Barrier(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to, uint32_t layers = 1);

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYER_GPUMEMORY_H_
