#ifndef KYTYLINK_APP_HEADSET_HEADSETIMAGE_H_
#define KYTYLINK_APP_HEADSET_HEADSETIMAGE_H_

#include "app/headset/xrCalls.h"
#include "app/player/gpu.h"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace KytyLink {

// A picture that the headset's runtime shows: it stays there until the next one is given. A few images take turns.
class HeadsetImage {
public:
	HeadsetImage() = default;
	~HeadsetImage() { Release(); }
	HeadsetImage(const HeadsetImage&)            = delete;
	HeadsetImage& operator=(const HeadsetImage&) = delete;

	// All that the runtime has, its favourite first.
	static std::vector<int64_t> Formats(const XrCalls& calls, XrSession session);
	// The colour spaces that it takes images of this kind in (XR_SONY_swapchain_color_space).
	static std::vector<XrColorSpaceSONY> Spaces(const XrCalls& calls, XrSession session, VkFormat format);
	// The kind that all of them have. VK_FORMAT_UNDEFINED: there is none that is of use.
	static VkFormat FormatOf(const std::vector<int64_t>& all);

	// What was there goes first, unless it is just like that. No frame may be out.
	// `space`: how the runtime is to read its numbers (XR_SONY_swapchain_color_space); without it, by the format, as OpenXR has it.
	XrResult Fit(const XrCalls& calls, XrSession session, const Gpu& gpu, VkFormat format, uint32_t width, uint32_t height, uint32_t layers = 1, std::optional<XrColorSpaceSONY> space = {});
	// How bright what is in it goes, in nits, for a runtime that wants to know (XR_SONY_hdr_metadata). 0: not known. Only for one with a `space`.
	void     Tell(float peak, float frame, float least);
	void     Release(); // before the session and the graphics card

	// Only so much of the next image is drawn into, from its upper left corner, and shown. At most all of it, which it is without a word.
	void Use(uint32_t width, uint32_t height);
	// The next image to be drawn into. False: the runtime still needs it, or `result` says what is wrong.
	bool     Take(XrResult& result);
	XrResult Give(); // after the frame that draws into it went out

	// For a picture that stands still. By OpenXR the runtime shows the image that it was given last. On a Steam Frame older ones of a menu were seen while it was given one only when something changed, and none while it
	// was given one with each refresh. So what is new is drawn into as many of them as there are, one each refresh: then they are all alike, whichever is shown, and nothing has to be drawn any more.
	void               IsNew() { m_has = m_alike = 0; } // what is to be drawn is not in any of them
	// Which one comes next is the runtime's choice. One that never gives some of them out does not show them either: so there is an end to it.
	[[nodiscard]] bool Lacks() const { return m_images.empty() || (m_has != (m_images.size() < 64 ? (uint64_t {1} << m_images.size()) - 1 : ~uint64_t {0}) && m_alike < 4 * m_images.size()); }

	[[nodiscard]] bool                  Shown() const { return m_given; } // there is something in it
	[[nodiscard]] bool                  IsHdr() const { return m_space == XR_COLOR_SPACE_BT2020_PQ_SONY; }
	[[nodiscard]] bool                  IsFine() const { return m_format == VK_FORMAT_R16G16B16A16_SFLOAT; } // finer than any picture that comes: nothing has to be dithered for it
	[[nodiscard]] uint32_t              Width() const { return m_width; }
	[[nodiscard]] uint32_t              Height() const { return m_height; }
	[[nodiscard]] uint32_t              UsedWidth() const { return m_used.width; }
	[[nodiscard]] uint32_t              UsedHeight() const { return m_used.height; }
	[[nodiscard]] uint32_t              Layers() const { return m_layers; }
	[[nodiscard]] size_t                Count() const { return m_images.size(); } // that take turns
	[[nodiscard]] VkImage               Image() const { return m_images[m_at].image; }
	[[nodiscard]] VkImageView           View(uint32_t layer) const { return m_views[size_t {m_at} * m_layers + layer]; }
	[[nodiscard]] XrSwapchainSubImage   What(uint32_t layer = 0) const; // is shown
	// A part of it, in parts of the whole from its upper left corner. Only whole pixels that lie in it.
	[[nodiscard]] XrSwapchainSubImage   Part(float left, float top, float right, float bottom) const;

private:
	static constexpr XrDuration MOST_WAIT = 100000000; // ns

	const XrCalls*                         m_calls = nullptr;
	VkDevice                               m_device = VK_NULL_HANDLE;
	XrSwapchain                            m_chain  = XR_NULL_HANDLE;
	std::vector<XrSwapchainImageVulkanKHR> m_images;
	std::vector<VkImageView>               m_views; // for each image one of each layer
	VkFormat                               m_format = VK_FORMAT_UNDEFINED;
	std::optional<XrColorSpaceSONY>        m_space;
	std::array<float, 3>                   m_told   = {};
	uint32_t                               m_width  = 0;
	uint32_t                               m_height = 0;
	uint32_t                               m_layers = 0;
	VkExtent2D                             m_used   = {}; // of the next one
	VkExtent2D                             m_shown  = {}; // and of the one that is shown
	uint32_t                               m_at     = 0;
	bool                                   m_ours   = false; // that one is, but may still have to be waited for
	bool                                   m_ready  = false;
	uint64_t                               m_has    = 0; // a bit for each of them that was given since IsNew,
	size_t                                 m_alike  = 0; // and how many times that was
	bool                                   m_given  = false;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_HEADSETIMAGE_H_
