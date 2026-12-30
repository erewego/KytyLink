#include "app/player/hdrScreen.h"

#include "app/player/gpu.h"

#include <SDL3/SDL_video.h>

#include <algorithm>
#include <vector>

namespace KytyLink {

namespace {

constexpr float SCRGB_NITS  = 80; // SDL says SDR's white in scRGB's numbers, of which 1 is so bright
constexpr float LEAST_WHITE = 80;
constexpr float MOST_WHITE  = 1000;

bool Offers(const Gpu& gpu) {
	uint32_t count = 0;
	if (vkGetPhysicalDeviceSurfaceFormatsKHR(gpu.Physical(), gpu.Surface(), &count, nullptr) != VK_SUCCESS) {
		return false;
	}
	std::vector<VkSurfaceFormatKHR> formats(count);
	if (vkGetPhysicalDeviceSurfaceFormatsKHR(gpu.Physical(), gpu.Surface(), &count, formats.data()) < 0) {
		return false;
	}
	formats.resize(count);
	return std::any_of(formats.begin(), formats.end(), [](const auto& f) { return HdrScreen::IsFormat(f.format) && f.colorSpace == HdrScreen::SPACE; });
}

bool Drives(const char* driver) {
	const char* now = SDL_GetCurrentVideoDriver();
	return now != nullptr && SDL_strcmp(now, driver) == 0;
}

} // namespace

VkHdrMetadataEXT HdrScreen::Metadata(const ScreenLight& light) {
	VkHdrMetadataEXT m {VK_STRUCTURE_TYPE_HDR_METADATA_EXT};
	m.displayPrimaryRed         = {0.708f, 0.292f};
	m.displayPrimaryGreen       = {0.170f, 0.797f};
	m.displayPrimaryBlue        = {0.131f, 0.046f};
	m.whitePoint                = {0.3127f, 0.3290f}; // D65
	m.maxLuminance              = light.Peak();
	m.minLuminance              = light.Least();
	m.maxContentLightLevel      = light.Peak();
	m.maxFrameAverageLightLevel = light.Frame();
	return m;
}

void HdrScreen::Begin(const Gpu& gpu, SDL_Window* window) {
	const auto pretended = m_pretended;
	*this                = {};
	m_pretended          = pretended;
	m_gpu                = &gpu;
	m_window             = window;
}

void HdrScreen::Look(uint64_t now_us) {
	if (m_window == nullptr || m_gpu->Surface() == VK_NULL_HANDLE) {
		return;
	}
	const bool windows = Drives("windows");
	const bool told    = windows || Drives("wayland"); // else only the driver's formats say it, as under X11
	const auto about   = SDL_GetWindowProperties(m_window);
	const bool system  = m_pretended.value_or(!told || SDL_GetBooleanProperty(about, SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN, false));
	const auto display = SDL_GetDisplayForWindow(m_window);
	if (m_looked_at == 0 || system != m_system || display != m_display || m_gpu->Surface() != m_surface || (!told && now_us >= m_looked_at + AGAIN_US)) {
		const bool offers = system && Offers(*m_gpu);
		m_refused         = m_refused && offers == m_offers && system == m_system && display == m_display && m_gpu->Surface() == m_surface;
		m_offers          = offers;
		m_system          = system;
		m_display         = display;
		m_surface         = m_gpu->Surface();
		m_looked_at       = now_us;
	}
	// (only Windows' number is taken: under Wayland it is the compositor's reference white, which SDL says since 3.4.20, and elsewhere SDL's 1 is none)
	m_white = windows && SDL_GetBooleanProperty(about, SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN, false) ? std::clamp(SDL_GetFloatProperty(about, SDL_PROP_WINDOW_SDR_WHITE_LEVEL_FLOAT, USUAL_WHITE / SCRGB_NITS) * SCRGB_NITS, LEAST_WHITE, MOST_WHITE)
	                            : USUAL_WHITE;
}

const char* HdrScreen::Why() const {
	return !m_system ? "it is off in the system or the screen has none" : !m_offers ? "the graphics driver offers none for this window" : m_refused ? "the graphics driver refused it" : "the screen shows it";
}

} // namespace KytyLink
