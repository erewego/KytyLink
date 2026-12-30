#ifndef KYTYLINK_APP_WINDOW_PANELSWITCH_H_
#define KYTYLINK_APP_WINDOW_PANELSWITCH_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

namespace KytyLink {

// Whether the eyes of a VR title are shown as the PS VR2's panel shows their numbers (ScreenWish::panel). To be compared while a title plays, and by somebody who wears the headset: a
// file "panel" beside the report says it, which a computer gets at by cable or ssh, and it is looked at once a second. In it 1: on, 0: off, 2 to 60: on and off in turn, so many
// seconds each; empty is on. Without the file KYTYLINK_PANEL=1 is on, and all else is off.
class PanelSwitch {
public:
	void               Begin(const std::filesystem::path& folder); // empty: there is no file
	[[nodiscard]] bool Is(uint64_t now_us);

	// For tests. None: nothing that is known.
	static std::optional<uint32_t> Read(std::string_view text);

private:
	std::filesystem::path m_file;
	uint32_t              m_usual = 0; // without the file
	uint32_t              m_says  = 0;
	uint64_t              m_look_at = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_PANELSWITCH_H_
