#ifndef KYTYLINK_APP_UI_PAINTER_H_
#define KYTYLINK_APP_UI_PAINTER_H_

#include "app/ui/element.h"
#include "app/ui/events.h"

#include <imgui.h>

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace KytyLink {

enum class Align : uint8_t { Left, Middle, Right };

// The buttons that the line of help names, and those that open the panel.
enum class Control : uint8_t { Press, Back, Erase, TabBefore, TabNext, Sideways, Share, Grips, Menu, LeftStick, RightStick };

// Draws in the pages' own units.
class Painter {
public:
	void Begin(ImDrawList* list, ImFont* font, float scale);

	[[nodiscard]] float Width(std::string_view text, float size) const;

	void Fill(const Rect& r, ImU32 colour, float round = 0);
	void Outline(const Rect& r, ImU32 colour, float thick, float round);
	void Line(float x0, float y0, float x1, float y1, ImU32 colour, float thick);
	void Disc(float x, float y, float radius, ImU32 colour);
	void Ring(float x, float y, float radius, ImU32 colour, float thick);
	// Whole, in the middle of the rectangle.
	void Image(const Rect& r, ImTextureRef texture, float width, float height, float round, ImU32 colour, ImDrawFlags corners = ImDrawFlags_RoundCornersAll);
	void Picture(const Rect& r, ImTextureRef texture, ImU32 colour); // as large as the rectangle, which may be larger than the page
	void Blend(const Rect& r, const std::array<ImU32, 4>& corners);  // from the upper left one with the clock
	void Mark(const Rect& r);                                        // the app's own
	void Turning(float x, float y, float radius, uint64_t now_us); // something is being waited for

	// One line in the middle of the height, or several from the top. What does not fit ends in "..."; then it returns false.
	bool Write(const Rect& r, std::string_view text, float size, ImU32 colour, Align align = Align::Left, int lines = 1);

	// Its picture at x, around the height y. Returns its width. `swaps`: Settings::swaps_buttons.
	float Button(float x, float y, Control control, By by, PadLook pad, bool swaps);
	[[nodiscard]] float ButtonWidth(Control control, By by, PadLook pad, bool swaps) const;

	void Clip(const Rect& r);
	void EndClip();

	[[nodiscard]] const std::vector<std::string>& Cut() const { return m_cut; } // what did not fit since Begin

private:
	[[nodiscard]] ImVec2 At(float x, float y) const { return {x * m_scale, y * m_scale}; }
	[[nodiscard]] float  Pixels(float size) const;
	void                 WriteLine(const Rect& r, std::string_view text, float size, ImU32 colour, Align align);

	ImDrawList*              m_list  = nullptr;
	ImFont*                  m_font  = nullptr;
	float                    m_scale = 1;
	std::vector<std::string> m_cut;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_PAINTER_H_
