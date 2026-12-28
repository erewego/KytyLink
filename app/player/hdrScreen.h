#ifndef KYTYLINK_APP_PLAYER_HDRSCREEN_H_
#define KYTYLINK_APP_PLAYER_HDRSCREEN_H_

#include "protocol/screenLight.h"

#include <volk.h>

#include <cstdint>
#include <optional>

struct SDL_Window;

namespace KytyLink {

class Gpu;

// Whether the screen that the window is on shows HDR now. Two have a say:
// - The graphics driver, by the formats it offers for the window. On Linux that is what the compositor takes; gamescope offers one only while it shows HDR.
// - The system, where SDL knows it: on Windows whether HDR is switched on for that screen, for the driver offers its formats also when it is not and Windows
//   would then make SDR of the picture by its own rule; and what a Wayland compositor prefers for the window.
class HdrScreen {
public:
	// The colour that the window's pictures have then.
	static constexpr VkColorSpaceKHR SPACE          = VK_COLOR_SPACE_HDR10_ST2084_EXT;
	// What the screen is told of a title that keeps to `light`: made for one with BT.2020's colours and so bright and dark, and with nothing in it that is brighter.
	static VkHdrMetadataEXT          Metadata(const ScreenLight& light);
	static constexpr float           USUAL_WHITE    = 203; // nits: ITU-R BT.2408
	static constexpr bool            IsFormat(VkFormat f) { return f == VK_FORMAT_A2B10G10R10_UNORM_PACK32 || f == VK_FORMAT_A2R10G10B10_UNORM_PACK32; }

	void Begin(const Gpu& gpu, SDL_Window* window);
	// Once in a refresh, and it costs nothing as long as nothing changes.
	void Look(uint64_t now_us);
	// The window could not get such pictures although all said so: not again before something changes.
	void Refused() { m_refused = true; }

	[[nodiscard]] bool        Can() const { return m_offers && m_system && !m_refused; }
	[[nodiscard]] float       White() const { return m_white; } // nits of SDR beside it
	[[nodiscard]] const char* Why() const;                      // a few words for the report

	// For a test, in place of what the system says. The driver still has to offer it.
	void Pretend(bool on) { m_pretended = on; }

private:
	static constexpr uint64_t AGAIN_US = 2000000; // where nobody tells when it changes

	const Gpu*          m_gpu     = nullptr;
	SDL_Window*         m_window  = nullptr;
	VkSurfaceKHR        m_surface = VK_NULL_HANDLE;
	uint32_t            m_display = 0;
	uint64_t            m_looked_at = 0; // at the formats; 0: not yet
	bool                m_offers  = false;
	bool                m_system  = false;
	bool                m_refused = false;
	float               m_white   = USUAL_WHITE;
	std::optional<bool> m_pretended;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PLAYER_HDRSCREEN_H_
