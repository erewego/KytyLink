#ifndef KYTYLINK_APP_HEADSET_HDRWAY_H_
#define KYTYLINK_APP_HEADSET_HDRWAY_H_

#include "app/headset/headsetImage.h"

#include <cstdint>
#include <string>
#include <vector>

namespace KytyLink {

// The way out for real HDR, where the headset's software has one. OpenXR's registry (1.1.63, read on 2026-12-30) has a single one that says HDR: with XR_SONY_swapchain_color_space
// (number 777, revision 1) a runtime names the colour spaces that it takes for each kind of image. Of these BT.2020 with PQ says how bright each number is, in nits, and is used here;
// for the linear ones and HLG the registry's text gives no such measure. XR_SONY_hdr_metadata (778, revision 1) tells the runtime how bright the picture goes. How bright the display goes no extension says.
//   https://registry.khronos.org/OpenXR/specs/1.1/man/html/XR_SONY_swapchain_color_space.html
//   https://registry.khronos.org/OpenXR/specs/1.1/man/html/XR_SONY_hdr_metadata.html
class HdrWay {
public:
	static constexpr XrColorSpaceSONY SPACE = XR_COLOR_SPACE_BT2020_PQ_SONY;

	// With each new session: its answers stay the same for as long as it lasts.
	void Look(const XrCalls& calls, XrSession session, bool has_extension, const std::vector<int64_t>& formats);
	// It was offered, and an image was then not made. What says that there will be none ends it for this session. Another error may pass: the title is shown without for a second, and after so many in a
	// row it ends all the same.
	void Failed(XrResult result, const std::string& name, uint64_t now_us);
	void Worked() { m_failed = 0; }
	void NotDrawn(); // it is offered, but the graphics card cannot draw into it

	[[nodiscard]] bool               Is() const { return m_format != VK_FORMAT_UNDEFINED && !m_refused && m_drawn; }
	[[nodiscard]] bool               Rests(uint64_t now_us) const { return now_us < m_again_at; }
	[[nodiscard]] bool               Refused() const { return m_refused; } // by the headset
	[[nodiscard]] VkFormat           Format() const { return m_format; }
	[[nodiscard]] const std::string& Says() const { return m_says; } // for the report

private:
	VkFormat    m_format  = VK_FORMAT_UNDEFINED; // of its images; undefined: there is none
	bool        m_refused = false;
	bool        m_drawn   = true;
	uint32_t    m_failed  = 0; // one after another
	uint64_t    m_again_at = 0;
	std::string m_says;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_HDRWAY_H_
