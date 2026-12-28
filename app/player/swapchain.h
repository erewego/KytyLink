#ifndef KYTYLINK_APP_PLAYER_SWAPCHAIN_H_
#define KYTYLINK_APP_PLAYER_SWAPCHAIN_H_

#include "app/player/gpu.h"
#include "app/player/player.h"

#include <cstdint>
#include <optional>
#include <vector>

struct SDL_Window;

namespace KytyLink {

// The images that the window shows, as large as the window is.
class Swapchain {
public:
	struct Wish {
		Showing showing = Showing::Newest;
		bool    hdr     = false; // 10 bits, BT.2020, PQ (hdrScreen.h)
		bool    copies  = false; // what is shown can be read back

		bool operator==(const Wish&) const = default;
	};

	void Begin(Gpu& gpu, SDL_Window* window) { m_gpu = &gpu, m_window = window; }
	void End(); // no frame may be out

	// Makes them anew when the window, the screen or the wish is another one. False with VK_SUCCESS: the window shows nothing now. VK_ERROR_FORMAT_NOT_SUPPORTED:
	// not in that colour; the other one can still be asked for.
	bool Fit(const Wish& wish, VkResult& result);
	// After Fit, for images in HDR: what the title keeps to. It cannot be taken back. False: none after some, and Fit is to make the images anew.
	bool Tell(const std::optional<ScreenLight>& light);
	[[nodiscard]] uint32_t Made() const { return m_made; } // so often
	[[nodiscard]] const std::optional<ScreenLight>& Told() const { return m_told; }
	// False: not now. With VK_SUCCESS: try again after Fit.
	bool     Acquire(VkResult& result);
	void     Submitted() { m_given = false; } // a frame that waits for Acquired() is out
	VkResult Present();
	// Where the screen takes one picture after the other, one that waits would only be late: until the last one is shown, but not for long.
	void WaitUntilShown() const;

	[[nodiscard]] VkFormat    Format() const { return m_format; }
	[[nodiscard]] VkExtent2D  Size() const { return m_size; }
	[[nodiscard]] VkImage     Image() const { return m_images[m_index].image; }
	[[nodiscard]] VkImageView View() const { return m_images[m_index].view; }
	[[nodiscard]] bool        CanCopy() const { return m_can_copy; }
	[[nodiscard]] VkSemaphore Acquired() const { return m_acquired; }           // a frame waits for it
	[[nodiscard]] VkSemaphore Drawn() const { return m_images[m_index].drawn; } // and gives this one
	[[nodiscard]] VkPresentModeKHR Mode() const { return m_mode; }

private:
	struct Shown {
		VkImage     image = VK_NULL_HANDLE;
		VkImageView view  = VK_NULL_HANDLE;
		VkSemaphore drawn = VK_NULL_HANDLE; // one for each image: when the screen is done with it is known only when the image comes back
	};

	void     Drop();
	VkResult Make(const Wish& wish, const VkSurfaceCapabilitiesKHR& can, VkExtent2D size);

	Gpu*               m_gpu       = nullptr;
	SDL_Window*        m_window    = nullptr;
	VkSwapchainKHR     m_swapchain = VK_NULL_HANDLE;
	VkSemaphore        m_acquired  = VK_NULL_HANDLE;
	std::vector<Shown> m_images;
	uint32_t           m_index     = 0;
	Wish               m_wish;
	std::optional<ScreenLight> m_told; // of these images
	VkFormat           m_format    = VK_FORMAT_UNDEFINED;
	VkExtent2D         m_size      = {};
	VkPresentModeKHR   m_mode      = VK_PRESENT_MODE_FIFO_KHR;
	bool               m_can_copy  = false;
	bool               m_given     = false; // an image, and nothing has been done with it yet
	bool               m_stale     = true; // the system said so
	uint64_t           m_number    = 0;    // of the last picture
	uint32_t           m_made      = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYER_SWAPCHAIN_H_
