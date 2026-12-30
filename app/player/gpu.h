#ifndef KYTYLINK_APP_PLAYER_GPU_H_
#define KYTYLINK_APP_PLAYER_GPU_H_

#include "transport/error.h"

#include <volk.h>

#include <pyrowave.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct SDL_Window;

namespace KytyLink {

// What somebody else needs of the graphics card who shows what is drawn on it: a headset's runtime.
struct GpuWish {
	std::vector<std::string>                    instance; // extensions
	std::vector<std::string>                    device;
	std::function<VkPhysicalDevice(VkInstance)> card; // the one to be used; null: any
};

// The graphics card, the way to it, and one frame at a time: the next one begins when the last is through. So nothing that a frame uses has to be there
// twice, and nothing waits in a queue: the player wants the newest picture, not the most.
class Gpu {
public:
	Gpu() = default;
	~Gpu() { End(); }
	Gpu(const Gpu&)            = delete;
	Gpu& operator=(const Gpu&) = delete;

	// `window`: it can show in it; null: it draws into memory.
	bool Begin(SDL_Window* window, Error& error);
	bool Begin(const GpuWish& wish, Error& error);
	void End();

	[[nodiscard]] VkInstance       Instance() const { return m_instance; }
	[[nodiscard]] VkPhysicalDevice Physical() const { return m_physical; }
	[[nodiscard]] VkDevice         Device() const { return m_device; }
	[[nodiscard]] VkQueue          Queue() const { return m_queue; }
	[[nodiscard]] uint32_t         Family() const { return m_family; }
	[[nodiscard]] VkSurfaceKHR     Surface() const { return m_surface; }
	[[nodiscard]] pyrowave_device  Pyro() const { return m_pyro; }
	[[nodiscard]] const char*      Name() const { return m_properties.deviceName; }
	[[nodiscard]] const std::string& Driver() const { return m_driver; } // whose it is, its version, and that of Vulkan
	[[nodiscard]] bool             IsProcessor() const { return m_properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU; } // in place of a card: many times slower
	[[nodiscard]] uint32_t         MostSize() const { return m_properties.limits.maxImageDimension2D; }
	[[nodiscard]] bool             KnowsWhenShown() const { return m_knows_when_shown; } // VK_KHR_present_wait
	[[nodiscard]] bool             SaysWhenSeen() const { return m_says_when_seen; } // VK_EXT_present_timing, and it may still not do it for a window
	[[nodiscard]] bool             TellsLight() const { return m_tells_light; } // VK_EXT_hdr_metadata
	// Of memory that has `need`, one that has `like` as well if there is one. UINT32_MAX: none.
	[[nodiscard]] uint32_t MemoryType(uint32_t bits, VkMemoryPropertyFlags need, VkMemoryPropertyFlags like) const;

	bool RemakeSurface(); // of the same window, when the system has thrown the old one away

	// Until the last frame is through.
	VkResult Finish();
	// All of a frame goes into Commands(). Once a picture was recorded it has to be submitted, or PyroWave waits for ever for the times that it takes of it.
	VkResult                      BeginFrame();
	[[nodiscard]] VkCommandBuffer Commands() const { return m_commands; }
	enum class Moment : uint8_t { Begin, Decoded, End, Count };
	void     Mark(Moment moment);
	VkResult Submit(VkSemaphore wait, VkSemaphore signal);
	// Of the last frame that Finish saw, how long the card took from one moment to the other; 0: not known.
	[[nodiscard]] uint32_t TookUs(Moment from, Moment to) const;

	// For a test: as if the card were lost by the next frame.
	void PretendLost() { m_pretend_lost = true; }
	// The same: as if the driver refused a device with all that it says it can do. Before Begin.
	void PretendRefuses() { m_pretend_refuses = true; }

private:
	bool Start(Error& error);
	bool MakeInstance(Error& error);
	bool PickCard(Error& error);
	bool Try(VkPhysicalDevice card);
	void Describe();
	bool MakeDevice(Error& error);
	void AskForLittle();
	void NoTimes();

	static constexpr auto MOMENTS = static_cast<uint32_t>(Moment::Count);

	SDL_Window*              m_window   = nullptr;
	GpuWish                  m_wish;
	VkInstance               m_instance = VK_NULL_HANDLE;
	VkSurfaceKHR             m_surface  = VK_NULL_HANDLE;
	VkPhysicalDevice         m_physical = VK_NULL_HANDLE;
	VkDevice                 m_device   = VK_NULL_HANDLE;
	VkQueue                  m_queue    = VK_NULL_HANDLE;
	uint32_t                 m_family   = 0;
	VkCommandPool            m_pool     = VK_NULL_HANDLE;
	VkCommandBuffer          m_commands = VK_NULL_HANDLE;
	VkFence                  m_fence    = VK_NULL_HANDLE;
	VkQueryPool              m_moments  = VK_NULL_HANDLE;
	pyrowave_device          m_pyro     = nullptr;
	VkPhysicalDeviceProperties            m_properties = {};
	VkPhysicalDeviceMemoryProperties      m_memory     = {};
	std::string                           m_driver;
	std::array<uint64_t, MOMENTS>         m_at         = {};
	uint32_t                              m_marked     = 0; // moments of the frame that is out
	bool                                  m_out        = false; // a frame is
	bool                                  m_can_mark   = false;
	bool                                  m_knows_when_shown = false;
	bool                                  m_says_when_seen   = false;
	bool                                  m_tells_light      = false;
	bool                                  m_pretend_lost     = false;
	bool                                  m_pretend_refuses  = false;

	// PyroWave reads them for as long as it lives.
	VkApplicationInfo                     m_app           = {};
	VkInstanceCreateInfo                  m_instance_info = {};
	VkDeviceCreateInfo                    m_device_info   = {};
	VkDeviceQueueCreateInfo               m_queue_info    = {};
	float                                 m_priority      = 1.0f;
	VkPhysicalDeviceFeatures2             m_features      = {};
	VkPhysicalDeviceVulkan11Features      m_features_11   = {};
	VkPhysicalDeviceVulkan12Features      m_features_12   = {};
	VkPhysicalDeviceVulkan13Features      m_features_13   = {};
	VkPhysicalDevicePresentIdFeaturesKHR  m_present_id    = {};
	VkPhysicalDevicePresentWaitFeaturesKHR m_present_wait = {};
	VkPhysicalDevicePresentId2FeaturesKHR    m_present_id_2   = {};
	VkPhysicalDevicePresentTimingFeaturesEXT m_present_timing = {};
	std::vector<const char*>              m_instance_extensions;
	std::vector<const char*>              m_device_extensions;
};

// "what (number)", the number being Vulkan's.
void SayResult(Error& error, const char* what, VkResult result);

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYER_GPU_H_
