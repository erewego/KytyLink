#include "app/ui/painter.h"

#include "app/ui/look.h"
#include "app/ui/texts.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace KytyLink {

namespace {
constexpr std::string_view DOTS = "\xE2\x80\xA6";

constexpr float BUTTON  = 14; // radius of a round one
constexpr float SYMBOL  = 6;  // half the size of a shape in it
constexpr float KEY     = 28; // height of a key or a shoulder button
constexpr float KEY_PAD = 9;

// The four buttons by the letters of an Xbox pad, and their shapes on a PlayStation's.
enum class Face : uint8_t { A, B, X, Y };

struct Name {
	const char* text  = nullptr; // null: a shape
	bool        round = false;
	Face        face  = Face::A; // whose shape
};

Name NameOf(Control control, By by, PadLook pad, bool swaps) {
	if (by == By::Keys) {
		switch (control) {
			case Control::Press: return {Say(Text::KeyEnter)};
			case Control::Back:
			case Control::Share: return {Say(Text::KeyEscape)}; // (which opens the panel, as Share does with the shoulders)
			case Control::Erase: return {Say(Text::KeyDelete)};
			case Control::TabNext: return {Say(Text::KeyTab)};
			default: return {};
		}
	}
	const bool other = swaps && pad != PadLook::Nintendo; // (there the letters lie the other way round, and the right one, which presses then, is its A as before)
	const auto face  = [&](Face usual, Face swapped) {
		static constexpr std::array<const char*, 4> LETTERS = {"A", "B", "X", "Y"};
		const Face                                  is      = other ? swapped : usual;
		return Name {pad == PadLook::PlayStation ? nullptr : LETTERS[static_cast<size_t>(is)], true, is};
	};
	switch (control) {
		case Control::Press: return face(Face::A, Face::B);
		case Control::Back: return face(Face::B, Face::A);
		case Control::Erase: return face(Face::X, Face::Y);
		case Control::TabBefore: return {pad == PadLook::Xbox ? "LB" : pad == PadLook::Nintendo ? "L" : "L1"};
		case Control::TabNext: return {pad == PadLook::Xbox ? "RB" : pad == PadLook::Nintendo ? "R" : "R1"};
		case Control::Sideways: return {};
		case Control::Share: return pad == PadLook::PlayStation ? Name {Say(Text::Share)} : Name {nullptr, true};
		case Control::Menu: return {nullptr, true};
		case Control::Grips: return {Say(Text::Grips)};
		case Control::LeftStick: return {"L3"};
		case Control::RightStick: return {"R3"};
	}
	return {};
}
} // namespace

void Painter::Begin(ImDrawList* list, ImFont* font, float scale) {
	m_list  = list;
	m_font  = font;
	m_scale = scale;
	m_cut.clear();
}

float Painter::Pixels(float size) const {
	return std::max(std::round(size * m_scale), 1.0f);
}

float Painter::Width(std::string_view text, float size) const {
	return text.empty() ? 0 : m_font->CalcTextSizeA(Pixels(size), FLT_MAX, 0, text.data(), text.data() + text.size()).x / m_scale;
}

void Painter::Fill(const Rect& r, ImU32 colour, float round) {
	m_list->AddRectFilled(At(r.x, r.y), At(r.Right(), r.Bottom()), colour, round * m_scale);
}

void Painter::Outline(const Rect& r, ImU32 colour, float thick, float round) {
	m_list->AddRect(At(r.x, r.y), At(r.Right(), r.Bottom()), colour, round * m_scale, thick * m_scale);
}

void Painter::Line(float x0, float y0, float x1, float y1, ImU32 colour, float thick) {
	m_list->AddLine(At(x0, y0), At(x1, y1), colour, thick * m_scale);
}

void Painter::Disc(float x, float y, float radius, ImU32 colour) {
	m_list->AddCircleFilled(At(x, y), radius * m_scale, colour);
}

void Painter::Ring(float x, float y, float radius, ImU32 colour, float thick) {
	m_list->AddCircle(At(x, y), radius * m_scale, colour, 0, thick * m_scale);
}

void Painter::Image(const Rect& r, ImTextureRef texture, float width, float height, float round, ImU32 colour, ImDrawFlags corners) {
	const float fit = std::min(r.w / width, r.h / height);
	const float w   = width * fit;
	const float h   = height * fit;
	const float x   = r.x + (r.w - w) / 2;
	const float y   = r.y + (r.h - h) / 2;
	m_list->AddImageRounded(texture, At(x, y), At(x + w, y + h), {0, 0}, {1, 1}, colour, round * m_scale, corners);
}

void Painter::Picture(const Rect& r, ImTextureRef texture, ImU32 colour) {
	m_list->AddImage(texture, At(r.x, r.y), At(r.Right(), r.Bottom()), {0, 0}, {1, 1}, colour);
}

void Painter::Blend(const Rect& r, const std::array<ImU32, 4>& corners) {
	m_list->AddRectFilledMultiColor(At(r.x, r.y), At(r.Right(), r.Bottom()), corners[0], corners[1], corners[2], corners[3]);
}

// app/icon/kytylink.svg, in its numbers.
void Painter::Mark(const Rect& r) {
	constexpr float SIDE   = 512;
	constexpr float MIDDLE = 256;
	constexpr float CENTRE = 398; // of the waves, from the top
	constexpr ImU32 GREEN  = IM_COL32(15, 143, 134, 255);
	constexpr ImU32 WHITE  = IM_COL32_WHITE;
	const float     unit   = r.w / SIDE;
	const auto      at     = [&](float beside, float y) { return At(r.x + (MIDDLE + beside) * unit, r.y + y * unit); };
	const auto      size   = [&](float units) { return units * unit * m_scale; };
	const auto      wave   = [&](float radius, float thick, float beside, float above) { // with round ends
		m_list->PathArcTo(at(0, CENTRE), size(radius), std::atan2(-above, -beside), std::atan2(-above, beside));
		m_list->PathStroke(WHITE, size(thick));
		for (const float side: {-1.0f, 1.0f}) {
			m_list->AddCircleFilled(at(side * beside, CENTRE - above), size(thick / 2), WHITE);
		}
	};
	Fill({r.x + 16 * unit, r.y + 16 * unit, 480 * unit, 480 * unit}, GREEN, 112 * unit);
	for (const float side: {-1.0f, 1.0f}) {
		m_list->PathLineTo(at(side * 134.2f, 106.4f));
		m_list->PathBezierQuadraticCurveTo(at(side * 148.2f, 94.2f), at(side * 148.2f, 113.7f));
		m_list->PathArcTo(at(0, CENTRE), size(214), std::atan2(-153.9f, side * 148.7f), std::atan2(-210.1f, side * 40.8f));
		const std::vector<ImVec2> ear(m_list->_Path.begin(), m_list->_Path.end());
		m_list->PathFillConcave(WHITE);
		m_list->AddPolyline(ear.data(), static_cast<int>(ear.size()), WHITE, size(10), ImDrawFlags_Closed);
	}
	wave(208, 52, 144.5f, 149.6f);
	wave(108, 48, 73.7f, 79);
	m_list->AddCircleFilled(at(0, CENTRE), size(33), WHITE);
}

void Painter::Turning(float x, float y, float radius, uint64_t now_us) {
	constexpr int   DOTS_AROUND = 8;
	constexpr float TAU         = 6.2831853f;
	const int       bright      = static_cast<int>(now_us / 110'000 % DOTS_AROUND);
	for (int i = 0; i < DOTS_AROUND; i++) {
		const float angle = TAU * static_cast<float>(i) / DOTS_AROUND;
		const int   age   = (bright - i + DOTS_AROUND) % DOTS_AROUND;
		Disc(x + radius * std::sin(angle), y - radius * std::cos(angle), radius * 0.19f, IM_COL32(120, 170, 255, 255 - age * 28));
	}
}

void Painter::WriteLine(const Rect& r, std::string_view text, float size, ImU32 colour, Align align) {
	const float width = align == Align::Left ? 0 : Width(text, size);
	const float x     = align == Align::Left ? r.x : align == Align::Right ? r.Right() - width : r.x + (r.w - width) / 2;
	const float px    = Pixels(size);
	const float y     = (r.y + r.h / 2) * m_scale - px / 2;
	m_list->AddText(m_font, px, {std::floor(x * m_scale), std::floor(y)}, colour, text.data(), text.data() + text.size());
}

bool Painter::Write(const Rect& r, std::string_view text, float size, ImU32 colour, Align align, int lines) {
	if (text.empty() || r.w <= 0) {
		return true;
	}
	const float px   = Pixels(size);
	const float room = r.w * m_scale + 0.5f;
	const float step = size * 1.2f;
	Rect        line = {r.x, r.y, r.w, lines > 1 ? step : r.h};
	const char* at   = text.data();
	const char* end  = at + text.size();
	for (int i = 0; i + 1 < lines && Width({at, end}, size) > r.w; i++) {
		const char* next = m_font->CalcWordWrapPosition(px, at, end, room);
		if (next <= at) {
			break;
		}
		WriteLine(line, {at, next}, size, colour, align);
		for (at = next; at < end && *at == ' '; at++) {}
		line.y += step;
	}
	const std::string_view rest(at, end);
	if (Width(rest, size) * m_scale <= room) {
		WriteLine(line, rest, size, colour, align);
		return true;
	}
	const char* stop = at;
	m_font->CalcTextSizeA(px, std::max(room - Width(DOTS, size) * m_scale, 1.0f), 0, at, end, &stop);
	while (stop > at && stop[-1] == ' ') {
		stop--;
	}
	std::string shortened(at, stop);
	shortened += DOTS;
	WriteLine(line, shortened, size, colour, align);
	m_cut.emplace_back(text);
	return false;
}

float Painter::ButtonWidth(Control control, By by, PadLook pad, bool swaps) const {
	const Name name = NameOf(control, by, pad, swaps);
	return name.round || name.text == nullptr ? 2 * BUTTON : std::max(Width(name.text, Style::TEXT_SMALL) + 2 * KEY_PAD, KEY);
}

float Painter::Button(float x, float y, Control control, By by, PadLook pad, bool swaps) {
	const Name  name  = NameOf(control, by, pad, swaps);
	const float width = ButtonWidth(control, by, pad, swaps);
	const float cx    = x + width / 2;
	if (control == Control::Sideways) {
		if (by == By::Keys) {
			Fill({x, y - KEY / 2, width, KEY}, Style::RAISED, 6);
		} else {
			Disc(cx, y, BUTTON, Style::RAISED);
		}
		for (const float side: {-1.0f, 1.0f}) {
			m_list->AddTriangleFilled(At(cx + side * 9, y), At(cx + side * 3, y - side * 5), At(cx + side * 3, y + side * 5), Style::WHITE);
		}
		return width;
	}
	if (!name.round) {
		Fill({x, y - KEY / 2, width, KEY}, Style::RAISED, 6);
		WriteLine({x, y - KEY / 2, width, KEY}, name.text != nullptr ? name.text : "", Style::TEXT_SMALL, Style::WHITE, Align::Middle);
		return width;
	}
	Disc(cx, y, BUTTON, Style::RAISED);
	if (name.text != nullptr) {
		WriteLine({x, y - BUTTON, width, 2 * BUTTON}, name.text, Style::TEXT_SMALL, Style::WHITE, Align::Middle);
	} else if (control == Control::Menu) {
		for (const float line: {-5.0f, 0.0f, 5.0f}) {
			Line(cx - SYMBOL, y + line, cx + SYMBOL, y + line, Style::WHITE, 2);
		}
	} else if (control == Control::Share && pad == PadLook::Nintendo) { // Minus
		Line(cx - SYMBOL, y, cx + SYMBOL, y, Style::WHITE, 2.4f);
	} else if (control == Control::Share) { // View: a window before another
		Outline({cx - 7, y - 6, 9, 8}, Style::WHITE, 1.6f, 1);
		Fill({cx - 3, y - 2, 10, 9}, Style::RAISED);
		Outline({cx - 2, y - 1, 9, 8}, Style::WHITE, 1.6f, 1);
	} else if (name.face == Face::A) {
		Line(cx - SYMBOL, y - SYMBOL, cx + SYMBOL, y + SYMBOL, Style::WHITE, 2.4f);
		Line(cx - SYMBOL, y + SYMBOL, cx + SYMBOL, y - SYMBOL, Style::WHITE, 2.4f);
	} else if (name.face == Face::B) {
		Ring(cx, y, SYMBOL + 1, Style::WHITE, 2.4f);
	} else if (name.face == Face::Y) {
		m_list->AddTriangle(At(cx, y - SYMBOL - 1), At(cx + SYMBOL + 1, y + SYMBOL - 1), At(cx - SYMBOL - 1, y + SYMBOL - 1), Style::WHITE, 2.4f * m_scale);
	} else {
		Outline({cx - SYMBOL, y - SYMBOL, 2 * SYMBOL, 2 * SYMBOL}, Style::WHITE, 2.4f, 0);
	}
	return width;
}

void Painter::Clip(const Rect& r) {
	m_list->PushClipRect(At(r.x, r.y), At(r.Right(), r.Bottom()), true);
}

void Painter::EndClip() {
	m_list->PopClipRect();
}

} // namespace KytyLink
