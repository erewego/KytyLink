#ifndef KYTYLINK_APP_WINDOW_PANELSWITCH_H_
#define KYTYLINK_APP_WINDOW_PANELSWITCH_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

namespace KytyLink {

// Whether a headset shows a title's numbers as its screen does, and those of a VR title's eyes as the PS VR2's panel (ScreenWish::panel). It does, unless KYTYLINK_PANEL=0 says that all are sRGB's as they
// once were (ThisSystem::Switch).
//
// To be compared while a title plays, and by somebody who wears the headset: with KYTYLINK_PANEL=file a file "panel" beside the report says it, which a computer gets at by cable or ssh. It is
// looked at once a second, and never without that word. In it 1: on, 0: off, 2 to 60: on and off in turn, so many seconds each. What is no such number, is empty, cannot be read or is no plain
// file says nothing: then it is as without the switch.
class PanelSwitch {
public:
	void               Begin(const std::filesystem::path& folder); // empty: there is no file
	[[nodiscard]] bool Is(uint64_t now_us);
	[[nodiscard]] bool ByFile() const { return !m_file.empty(); }

	// For tests. None: nothing that is known.
	static std::optional<uint32_t> Read(std::string_view text);

private:
	std::filesystem::path m_file;
	uint32_t              m_says    = 0;
	uint64_t              m_look_at = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_PANELSWITCH_H_
