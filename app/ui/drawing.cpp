// How the pages look.
#include "app/ui/focus.h"
#include "app/ui/look.h"
#include "app/ui/pages.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace KytyLink {

namespace {
using namespace Style;

std::string_view FirstLetter(std::string_view name) {
	size_t length = name.empty() ? 0 : 1;
	while (length < name.size() && (static_cast<unsigned char>(name[length]) & 0xC0) == 0x80) {
		length++;
	}
	return name.substr(0, length);
}

// Where the whole cut lies, when the logo itself is to lie there.
Rect WholeLogo(const Backdrop::Side& of, const Rect& logo) {
	const float w = logo.w / of.logo_solid.w;
	const float h = logo.h / of.logo_solid.h;
	return {logo.x - of.logo_solid.x * w, logo.y - of.logo_solid.y * h, w, h};
}

constexpr float FADE        = 6; // no more than lies below a name at rest
constexpr ImU32 WHOLE       = IM_COL32_WHITE;
constexpr ImU32 PICTURE_DIM = IM_COL32(255, 255, 255, 90); // of one that cannot be started

ImU32 Seen(ImU32 colour, float seen) {
	return (colour & ~IM_COL32_A_MASK) | static_cast<ImU32>(std::lround(seen * static_cast<float>(colour >> IM_COL32_A_SHIFT))) << IM_COL32_A_SHIFT;
}

float Soft(float t) {
	return t * t * (3 - 2 * t);
}
} // namespace

void Pages::Draw() {
	if (!OverTitle()) {
		m_painter.Fill({0, 0, m_width, m_height}, GROUND);
	}
	if (m_page == Page::Library) {
		DrawBackdrop();
	}
	const int focus = Focus();
	bool      clips = false;
	m_tile_cut      = false;
	for (size_t i = 0; i < m_elements.size(); i++) {
		const auto& e = m_elements[i];
		const Rect  r = Shown(e);
		if (m_question == Question::Starting && !e.top) { // nothing is before the picture
			continue;
		}
		if (e.scrolls && (r.Bottom() <= m_view.y || r.y >= m_view.Bottom())) {
			continue;
		}
		if (e.scrolls != clips) {
			clips = e.scrolls;
			if (clips) {
				m_painter.Clip(m_view);
			} else {
				m_painter.EndClip();
			}
		}
		Draw(e, static_cast<int>(i) == focus);
	}
	if (clips) {
		m_painter.EndClip();
	}
	if (const float hidden = m_content - m_view.h; hidden > 1 && m_question == Question::None) {
		const float length = std::max(m_view.h * m_view.h / m_content, 40.0f);
		const Rect  bar    = {m_width - (MARGIN + SCROLL_BAR) / 2, m_view.y, SCROLL_BAR, m_view.h};
		m_painter.Fill(bar, RAISED, SCROLL_BAR / 2);
		m_painter.Fill({bar.x, bar.y + (bar.h - length) * m_scroll / hidden, bar.w, length}, GREY, SCROLL_BAR / 2);
	}
	DrawHelp();
	if (m_pointer && m_dot && m_by == By::Pointer) {
		m_painter.Disc(m_px, m_py, 8, SHADE);
		m_painter.Disc(m_px, m_py, 5.5f, WHITE);
	}
}

void Pages::Draw(const Element& e, bool focused) {
	auto&       p     = m_painter;
	const Rect  r     = Shown(e);
	const ImU32 text  = !e.enabled ? DIM : e.faint ? GREY : WHITE;
	const Align align = e.centred ? Align::Middle : Align::Left;
	switch (e.look) {
		case Look::Label: p.Write(r, e.text, TEXT_SMALL, e.warns ? AMBER : ACCENT, align); break;
		case Look::Note: p.Write(r, e.text, TEXT_SMALL, GREY, align); break;
		case Look::Name: p.Write(r, e.text, TEXT_NAME, WHITE, align, r.h > 2 * TEXT_NAME ? 2 : 1); break;
		case Look::Head: p.Write(r, e.text, TEXT_HEAD, e.warns ? AMBER : WHITE, align); break;
		case Look::Shade: p.Fill(r, SHADE); break;
		case Look::PanelWay: DrawPanelWay(e.centred ? r.CentreX() - DrawPanelWay(0, 0, false) / 2 : r.x, r.CentreY(), true); break;
		case Look::Mark: p.Mark(r); break;
		case Look::Dot: p.Disc(r.x + r.w / 2, r.CentreY(), r.w / 2, e.warns ? AMBER : ACCENT); break;
		case Look::Picture: DrawPicture(e.id, e.text, r, true); break;
		case Look::Panel:
			p.Fill(r, e.marked ? PANEL_CLEAR : PANEL, ROUND);
			p.Outline(r, LINE, 1, ROUND);
			if (focused) {
				p.Fill(r, FOCUS, ROUND);
				p.Outline(r, ACCENT, FOCUS_LINE, ROUND);
			}
			break;
		case Look::Spinner: {
			constexpr float RADIUS = 11;
			const float     width  = 2 * RADIUS + (e.text.empty() ? 0.0f : 14 + p.Width(e.text, TEXT_SMALL));
			const float     x      = e.centred || e.text.empty() ? r.CentreX() - width / 2 : r.x;
			p.Turning(x + RADIUS, r.CentreY(), RADIUS, m_now);
			p.Write({x + 2 * RADIUS + 14, r.y, r.Right() - x - 2 * RADIUS - 14, r.h}, e.text, TEXT_SMALL, GREY);
			break;
		}
		case Look::Tab: {
			const float round = r.h / 2;
			if (e.marked) {
				p.Fill(r, RAISED, round);
			}
			if (focused) {
				p.Fill(r, FOCUS, round);
				p.Outline(r, ACCENT, FOCUS_LINE, round);
			}
			Rect inside = r;
			if (e.act == Act::Leave) {
				p.Line(r.x + 26, r.CentreY() - 7, r.x + 19, r.CentreY(), WHITE, 2.4f);
				p.Line(r.x + 19, r.CentreY(), r.x + 26, r.CentreY() + 7, WHITE, 2.4f);
				inside.x += 16;
				inside.w -= 16;
			}
			p.Write(inside, e.text, TEXT, !e.enabled ? DIM : e.marked || focused || e.act == Act::Leave ? WHITE : GREY, Align::Middle);
			break;
		}
		case Look::System: {
			const float round = r.h / 2;
			p.Fill(r, RAISED, round);
			if (focused) {
				p.Fill(r, FOCUS, round);
				p.Outline(r, ACCENT, FOCUS_LINE, round);
			}
			p.Disc(r.x + SYSTEM_DOT, r.CentreY(), 6, ACCENT);
			p.Write({r.x + SYSTEM_NAME, r.y, r.w - SYSTEM_NAME - SYSTEM_DOT + 2, r.h}, e.text, TEXT_SMALL, WHITE);
			break;
		}
		case Look::TitleCard: DrawTitleCard(e.id, r); break;
		case Look::Logo: DrawLogo(e.id, e.text, r); break;
		case Look::Choice: {
			constexpr float AWAY  = 5; // the line around what has the focus, which is to be seen on the accent too
			const bool      filled = e.marked && e.enabled;
			p.Fill(r, filled ? ACCENT : e.enabled ? RAISED : RAISED_DIM, ROUND);
			if (focused) {
				p.Outline(r.Inside(-AWAY), WHITE, FOCUS_LINE, ROUND + AWAY);
			}
			const ImU32 colour = !e.enabled ? DIM : filled ? ON_ACCENT : WHITE;
			const Rect  room   = {r.x + 6, r.y, r.w - 12, r.h};
			if (e.note.empty()) {
				p.Write(room, e.text, TEXT, colour, Align::Middle);
			} else {
				p.Write({room.x, r.y + 5, room.w, 28}, e.text, TEXT, colour, Align::Middle);
				p.Write({room.x, r.y + 31, room.w, 18}, e.note, TEXT_WITHIN, GREY, Align::Middle);
			}
			break;
		}
		case Look::Card: {
			p.Fill(r, PANEL, ROUND);
			if (focused) {
				p.Fill(r, FOCUS, ROUND);
				p.Outline(r, ACCENT, FOCUS_LINE, ROUND);
			}
			const float value = p.Width(e.value, TEXT) + 1;
			const float right = r.Right() - Style::CROSS - 20;
			const Rect  left  = {r.x + 28, r.y, right - value - 24 - r.x - 28, r.h};
			if (e.note.empty()) {
				p.Write(left, e.text, TEXT_NAME, text);
			} else {
				p.Write({left.x, r.y + 12, left.w, 34}, e.text, TEXT_NAME, text);
				p.Write({left.x, r.y + 48, left.w, 24}, e.note, TEXT_SMALL, GREY);
			}
			const ImU32 colour = e.warns ? AMBER : !e.enabled ? DIM : e.marked ? ACCENT : e.faint ? GREY : VALUE;
			p.Write({right - value, r.y, value, r.h}, e.value, TEXT, colour, Align::Right);
			break;
		}
		case Look::Row: {
			p.Fill(r, PANEL, ROUND);
			if (focused) {
				p.Fill(r, FOCUS, ROUND);
				p.Outline(r, ACCENT, FOCUS_LINE, ROUND);
			}
			const bool  turns = e.act == Act::Change;
			const float right = turns ? 64.0f : 28.0f;
			const float width = turns ? 320 - 2 * 48 : e.value.empty() ? 0 : r.w / 2;
			const Rect  left  = {r.x + 28, r.y, r.w - 28 - 24 - width - (turns ? 112 : 28), r.h};
			if (e.note.empty()) {
				p.Write(left, e.text, TEXT, text);
			} else {
				const float top = r.y + (r.h - 54) / 2; // of both lines
				p.Write({left.x, top, left.w, 30}, e.text, TEXT, text);
				p.Write({left.x, top + 31, left.w, 24}, e.note, TEXT_SMALL, e.warns ? AMBER : GREY);
			}
			if (e.steps != 0) { // a line with a place for each step, the middle marked, and where it stands
				const float from   = r.Right() - right - width + 16;
				const float across = width - 32;
				const float y      = r.CentreY();
				const auto  place  = [&](int step) { return from + across * static_cast<float>(step + e.steps) / static_cast<float>(2 * e.steps); };
				const ImU32 colour = !e.enabled ? DIM : VALUE;
				p.Line(from, y, from + across, y, LINE, 4);
				p.Line(place(0), y - 9, place(0), y + 9, !e.enabled ? DIM : GREY, 2);
				p.Line(place(0), y, place(e.step), y, colour, 4);
				p.Disc(place(e.step), y, 9, colour);
				break;
			}
			p.Write({r.Right() - right - width, r.y, width, r.h}, e.value, TEXT, !e.enabled ? DIM : turns ? VALUE : GREY, turns ? Align::Middle : Align::Right);
			break;
		}
		case Look::Cross: {
			if (m_by == By::Pad && m_pad == PadLook::PlayStation) { // there it is the name of a button, and of another one than unpairs
				break;
			}
			const bool  under = m_pointer && m_by == By::Pointer && r.Holds(m_px, m_py);
			const float x     = r.CentreX();
			const float y     = r.CentreY();
			if (under) {
				p.Disc(x, y, 22, RAISED);
			}
			p.Line(x - 7, y - 7, x + 7, y + 7, under ? WHITE : GREY, 2.4f);
			p.Line(x - 7, y + 7, x + 7, y - 7, under ? WHITE : GREY, 2.4f);
			break;
		}
		case Look::Arrow: {
			const float side = e.act == Act::Change ? 1.0f : -1.0f;
			const float x    = r.CentreX();
			const float y    = r.CentreY();
			p.Line(x - side * 4, y - 8, x + side * 4, y, e.enabled ? GREY : DIM, 2.4f);
			p.Line(x + side * 4, y, x - side * 4, y + 8, e.enabled ? GREY : DIM, 2.4f);
			break;
		}
		case Look::Button:
		case Look::Key: {
			const bool key = e.look == Look::Key;
			p.Fill(r, e.marked ? ACCENT : key && !e.enabled ? PANEL : RAISED, ROUND);
			if (focused) {
				p.Fill(r, FOCUS, ROUND);
				p.Outline(r, e.marked ? WHITE : ACCENT, FOCUS_LINE, ROUND);
			}
			const ImU32 colour = !e.enabled ? DIM : e.marked ? ON_ACCENT : WHITE;
			if (e.act == Act::Type && e.which == '\b') {
				const float x = r.CentreX();
				const float y = r.CentreY();
				p.Line(x - 18, y, x - 8, y - 11, colour, 2.4f);
				p.Line(x - 18, y, x - 8, y + 11, colour, 2.4f);
				p.Line(x - 8, y - 11, x + 16, y - 11, colour, 2.4f);
				p.Line(x - 8, y + 11, x + 16, y + 11, colour, 2.4f);
				p.Line(x + 16, y - 11, x + 16, y + 11, colour, 2.4f);
				p.Line(x - 1, y - 4, x + 8, y + 4, colour, 2.4f);
				p.Line(x - 1, y + 4, x + 8, y - 4, colour, 2.4f);
			} else if (e.act == Act::Type && e.which == '.') { // the letter would be a speck
				p.Disc(r.CentreX(), r.CentreY() + 8, 3.5f, colour);
			} else {
				p.Write(r, e.text, key ? TEXT_HEAD : TEXT, colour, Align::Middle);
			}
			break;
		}
		case Look::Cell: {
			p.Fill(r, PANEL, ROUND);
			p.Outline(r, e.marked ? ACCENT : LINE, e.marked ? 2.0f : 1.0f, ROUND);
			if (m_page == Page::Code) {
				p.Write(r, e.text, 46, WHITE, Align::Middle);
				break;
			}
			// The end is what is being typed, so it is the beginning that gives way.
			const Rect inside = r.Inside(20);
			p.Clip(inside);
			const float width = p.Width(e.text, TEXT_NAME);
			const float x     = inside.x - std::max(width + 4 - inside.w, 0.0f);
			p.Write({x, r.y, width + 4, r.h}, e.text, TEXT_NAME, WHITE);
			p.Line(x + width + 2, r.CentreY() - 15, x + width + 2, r.CentreY() + 15, ACCENT, 2);
			p.EndClip();
			break;
		}
		case Look::Figure:
			p.Write({r.x, r.y, r.w / 2 - 8, r.h}, e.text, TEXT, GREY);
			p.Write({r.x + r.w / 2 - 8, r.y, r.w / 2 + 8, r.h}, e.value, TEXT, e.warns ? AMBER : VALUE, Align::Right);
			break;
		case Look::Tile:
			if (focused) {
				p.Fill(r, FOCUS, ROUND);
				p.Outline(r, ACCENT, FOCUS_LINE, ROUND);
			}
			DrawTile(e, r);
			break;
	}
}

// The background of the title in focus, over that of the one before, over GROUND. Behind the library it fills the page and is dark; while a title
// starts, it is seen as it is, but for a soft dark edge at the bottom, where the text stands.
void Pages::DrawBackdrop() {
	const float whole = Soft(m_whole);
	// Always at the same place, over the whole page: only the dark over it goes and comes. On a page of another shape its edges are cut.
	const auto  place = [&](float shape) { // width by height
		const float w = std::max(m_width, m_height * shape);
		const float h = w / shape;
		return Rect {(m_width - w) / 2, (m_height - h) / 2, w, h};
	};
	for (const auto* side: {&m_backdrop.Before(), &m_backdrop.Here()}) {
		if (side->picture != nullptr && side->seen > 0) {
			m_painter.Picture(place(static_cast<float>(side->picture->Width) / static_cast<float>(side->picture->Height)), side->picture->GetTexRef(), Seen(WHOLE, side->seen));
		}
	}
	if (const auto& here = m_backdrop.Here(); here.started != nullptr && here.start_seen > 0) {
		m_painter.Picture(place(static_cast<float>(here.started->Width) / static_cast<float>(here.started->Height)), here.started->GetTexRef(), Seen(WHOLE, here.start_seen));
	}
	if (m_backdrop.IsSeen() && (whole < 1 || m_question == Question::Starting)) {
		DrawDark(1 - whole);
	}
	if (const auto& here = m_backdrop.Here(); here.logo != nullptr && !here.logo_low && whole > 0) {
		// Where the title has it. Only what would lie beyond the page's edge is moved, by no more than it needs: a logo is there to be read.
		constexpr float APART = 16;
		const Rect      layer = place(here.layer_shape);
		const Rect      room  = {APART, APART, m_width - 2 * APART, m_height - BOTTOM - START_ROOM - 2 * APART};
		const Rect      cut   = {layer.x + here.logo_at.x * layer.w, layer.y + here.logo_at.y * layer.h, here.logo_at.w * layer.w, here.logo_at.h * layer.h};
		const Rect      logo  = {cut.x + here.logo_solid.x * cut.w, cut.y + here.logo_solid.y * cut.h, here.logo_solid.w * cut.w, here.logo_solid.h * cut.h};
		const float     fits  = std::min({1.0f, room.w / logo.w, room.h / logo.h});
		const float     w     = logo.w * fits;
		const float     h     = logo.h * fits;
		const float     x     = std::max(std::min(logo.x, room.Right() - w), room.x);
		const float     y     = std::max(std::min(logo.y, room.Bottom() - h), room.y);
		m_painter.Picture(WholeLogo(here, {x, y, w, h}), here.logo->GetTexRef(), Seen(WHOLE, std::min(whole, here.logo_alone) * here.logo_seen));
	}
}

// GROUND over it all, as much as the text needs that stands there. From left to right it is the same: anything else looks like a smear. `dark`: how much of what the
// library needs. While a title starts there is a soft edge at the bottom besides, from its first moment and never above the other one but instead of it, whichever is darker.
void Pages::DrawDark(float dark) {
	constexpr int   STEPS = 16;
	constexpr float FROM  = TOP + BAND / 2;
	constexpr float TO    = TOP + 2 * BAND;

	const auto strip = [&](float y0, float y1, float share0, float share1) {
		const ImU32 above = Seen(GROUND, 1 - share0);
		const ImU32 below = Seen(GROUND, 1 - share1);
		m_painter.Blend({0, y0, m_width, y1 - y0}, {above, above, below, below});
	};
	const auto library = [&](float share) { return 1 - (1 - share) * dark; };
	const auto over    = [&](float y0, float y1, const auto& share) {
		for (int i = 0; i < STEPS; i++) {
			const float t0 = static_cast<float>(i) / STEPS;
			const float t1 = static_cast<float>(i + 1) / STEPS;
			strip(y0 + (y1 - y0) * t0, y0 + (y1 - y0) * t1, share(t0), share(t1));
		}
	};
	const float edges = library(EDGES_SHARE);
	const float names = library(NAMES_SHARE);
	strip(0, FROM, edges, edges);
	over(FROM, TO, [&](float t) { return edges + (names - edges) * Soft(t); });
	if (m_question == Question::Starting) {
		const auto& here = m_backdrop.Here(); // (it is to be as dark at the middle of a logo that stands there: CutOut counts on that)
		const float up   = here.logo_low && here.logo != nullptr ? here.logo_seen * LogoSize(m_width).h / 2 : 0;
		const float text = m_height - BOTTOM - START_ROOM - up;
		strip(TO, text - START_FADE, names, names);
		over(text - START_FADE, text + START_DARK, [&](float t) { return std::min(names, 1 - (1 - EDGES_SHARE) * Soft(t)); });
		strip(text + START_DARK, m_height, EDGES_SHARE, EDGES_SHARE);
		return;
	}
	const float end = m_height - (HasHelp() ? BOTTOM : 0);
	strip(TO, end, names, names);
	strip(end, m_height, edges, edges);
}

// The picture is the one that is behind the page: whole, and at the top. Until it is there the card is plain.
void Pages::DrawTitleCard(const std::string& title, const Rect& r) {
	constexpr int STEPS = 16;
	m_painter.Fill(r, PANEL, CARD_ROUND);
	if (const auto& here = m_backdrop.Here(); here.title == title && here.picture != nullptr && here.seen > 0) {
		m_painter.Image({r.x, r.y, r.w, CARD_PICTURE}, here.picture->GetTexRef(), static_cast<float>(here.picture->Width), static_cast<float>(here.picture->Height), CARD_ROUND, Seen(WHOLE, here.seen), ImDrawFlags_RoundCornersTop);
		for (int i = 0; i < STEPS; i++) {
			const float t0    = static_cast<float>(i) / STEPS;
			const float t1    = static_cast<float>(i + 1) / STEPS;
			const ImU32 above = Seen(PANEL, Soft(t0));
			const ImU32 below = Seen(PANEL, Soft(t1));
			m_painter.Blend({r.x, r.y + CARD_FADE + (CARD_FADED - CARD_FADE) * t0, r.w, (CARD_FADED - CARD_FADE) / STEPS}, {above, above, below, below});
		}
		m_painter.Fill({r.x, r.y + CARD_FADED, r.w, CARD_PICTURE - CARD_FADED + 1}, PANEL);
	}
	m_painter.Outline(r, LINE, 1, CARD_ROUND);
}

// The logo in place of a name, where there is so much room beside it.
Rect Pages::LogoSize(float room) const {
	const auto& here  = m_backdrop.Here();
	const float shape = here.logo_solid.w * static_cast<float>(here.logo->Width) / (here.logo_solid.h * static_cast<float>(here.logo->Height));
	const float w     = std::min({LOGO_WIDTH, LOGO_HEIGHT * shape, room});
	return {0, 0, w, w / shape};
}

// At the lower edge of the rectangle, on its left. While the title starts, its name is in one line and no larger than others have it there.
void Pages::DrawLogo(const std::string& title, std::string_view name, const Rect& r) {
	const auto& here     = m_backdrop.Here();
	const float seen     = here.title == title && here.logo != nullptr ? here.logo_seen : 0;
	const bool  starting = m_question == Question::Starting;
	if (seen < 1) {
		const float size = starting ? TEXT_NAME : TEXT_HEAD;
		const bool  two  = !starting && m_painter.Width(name, size) > r.w; // lines
		const float high = starting ? START_NAME : (two ? 2 : 1) * 1.2f * size;
		m_painter.Write({r.x, r.Bottom() - high, r.w, high}, name, size, Seen(WHITE, 1 - seen), Align::Left, two ? 2 : 1);
	}
	if (seen > 0) {
		const auto [x, y, w, h] = LogoSize(r.w);
		const float below       = starting ? (START_NAME - 0.6f * TEXT_NAME) / 2 : 0; // the letters of the name end there
		m_painter.Picture(WholeLogo(here, {r.x, r.Bottom() - below - h, w, h}), here.logo->GetTexRef(), Seen(WHOLE, seen));
	}
}

void Pages::DrawPicture(const std::string& title, std::string_view name, const Rect& r, bool enabled) {
	auto* texture = m_pictures.Get(m_data, title, static_cast<int>(std::ceil(r.w * m_scale)), static_cast<int>(std::ceil(r.h * m_scale)));
	if (texture == nullptr || texture->Width != texture->Height) {
		m_painter.Fill(r, RAISED, TILE_ROUND);
	} else if (!enabled) { // it is dimmed, and what is behind the page would shine through
		m_painter.Fill(r, GROUND, TILE_ROUND);
	}
	if (texture != nullptr) {
		m_painter.Image(r, texture->GetTexRef(), static_cast<float>(texture->Width), static_cast<float>(texture->Height), TILE_ROUND, enabled ? WHOLE : PICTURE_DIM);
	} else {
		m_painter.Write(r, FirstLetter(name), r.w * 0.45f, DIM, Align::Middle);
	}
}

void Pages::DrawTile(const Element& e, const Rect& r) {
	const Rect picture = {r.x + TILE_PAD, r.y + TILE_PAD, r.w - 2 * TILE_PAD, r.w - 2 * TILE_PAD};
	const Rect name    = {picture.x + 2, picture.Bottom() + TILE_GAP, picture.w - 4, TILE_NAME};
	DrawPicture(e.id, e.text, picture, e.enabled);
	if (e.marked) {
		const float w     = m_painter.Width(Say(Text::Vr), TEXT_SMALL) + 16;
		const Rect  badge = {picture.Right() - w - 8, picture.y + 8, w, 26};
		m_painter.Fill(badge, SHADE, 13);
		m_painter.Write(badge, Say(Text::Vr), TEXT_SMALL, e.enabled ? WHITE : GREY, Align::Middle);
	}
	if (!e.note.empty()) {
		const float w     = std::min(m_painter.Width(e.note, TEXT_SMALL) + 17, picture.w - 16);
		const Rect  badge = {picture.x + 8, picture.Bottom() - 34, w, 26};
		m_painter.Fill(badge, SHADE, 13);
		m_painter.Write(badge, e.note, TEXT_SMALL, AMBER, Align::Middle);
	}
	// While the page moves, names fade before its edge cuts through them.
	const float over  = std::max(name.Bottom() - m_view.Bottom(), m_view.y - name.y);
	const float shown = std::clamp(-over / FADE, 0.0f, 1.0f);
	const ImU32 clear = static_cast<ImU32>(shown * 255) << IM_COL32_A_SHIFT;
	const bool  whole = shown > 0 && m_painter.Write(name, e.text, TEXT_SMALL, (WHITE & ~IM_COL32_A_MASK) | clear, Align::Left, 2);
	m_tile_cut        = m_tile_cut || (!whole && e.key == m_focus);
}

// The title's picture, which has nothing on the black beside it.
Rect Pages::TitleAt() const {
	const auto& shown = State().figures.shown;
	const float shape = shown.width != 0 && shown.height != 0 ? static_cast<float>(shown.width) / static_cast<float>(shown.height) : m_width / m_height;
	const float w     = std::min(m_width, m_height * shape);
	const float h     = std::min(m_height, m_width / shape);
	return {(m_width - w) / 2, (m_height - h) / 2, w, h};
}

float Pages::DrawPanelWay(float x, float y, bool draws) {
	using Way         = PanelWay::By;
	const auto& way   = State().to_panel;
	const bool  keys  = way.by == Way::Key || (way.by == Way::Shoulders && m_by == By::Keys); // (Escape does it with a pad as well)
	const By    by    = keys ? By::Keys : By::Pad;
	const float from  = x;
	static constexpr std::array KEY       = {Control::Share};
	static constexpr std::array SHOULDERS = {Control::TabBefore, Control::TabNext, Control::Share};
	static constexpr std::array GRIPS     = {Control::Grips, Control::Menu};
	static constexpr std::array STICKS    = {Control::Grips, Control::LeftStick, Control::RightStick};
	const auto parts = keys ? std::span<const Control>(KEY) : way.by == Way::Shoulders ? std::span<const Control>(SHOULDERS) : way.by == Way::Grips ? std::span<const Control>(GRIPS) : std::span<const Control>(STICKS);
	const auto  write = [&](std::string_view text, ImU32 colour) {
		const float w = m_painter.Width(text, TEXT_SMALL) + 1;
		if (draws) {
			m_painter.Write({x, y - 14, w, 28}, text, TEXT_SMALL, colour);
		}
		x += w;
	};
	for (const Control part: parts) {
		if (x != from) {
			x += 5;
			write("+", GREY);
			x += 5;
		}
		x += draws ? m_painter.Button(x, y, part, by, way.pad, false) : m_painter.ButtonWidth(part, by, way.pad, false);
	}
	x += 12;
	write(Say(Text::PanelIs), m_alone ? WHITE : GREY);
	return x - from;
}

// While the picture is there alone. Below, in the middle: what the emulator says itself (its notices, a code, its figures) is above, and so is the sign.
void Pages::DrawHint() {
	constexpr float HEIGHT = 44;
	constexpr float PAD    = 16;
	constexpr float EDGE   = 24;

	const Rect  picture = TitleAt();
	const float wide    = DrawPanelWay(0, 0, false);
	m_hint              = {picture.CentreX() - wide / 2 - PAD, picture.Bottom() - EDGE - HEIGHT, wide + 2 * PAD, HEIGHT};
	m_painter.Fill(m_hint, PANEL_CLEAR, HEIGHT / 2);
	m_painter.Outline(m_hint, LINE, 1, HEIGHT / 2);
	DrawPanelWay(m_hint.x + PAD, m_hint.CentreY(), true);
}

// In the upper right corner of the title's picture, where the panel comes too.
void Pages::DrawSign() {
	constexpr float HEIGHT = 34;
	constexpr float PAD    = 14;
	constexpr float DOT    = 10;
	constexpr float EDGE   = 16;

	const char* const text    = Say(State().no_picture ? Text::NoPicture : Text::WeakNetwork);
	const Rect        picture = TitleAt();
	const float       wide    = m_painter.Width(text, TEXT_SMALL) + 1;
	m_sign.w                  = PAD + DOT + 10 + wide + PAD;
	m_sign.h                  = HEIGHT;
	m_sign.x                  = picture.Right() - EDGE - m_sign.w;
	m_sign.y                  = picture.y + EDGE;
	m_painter.Fill(m_sign, PANEL_CLEAR, HEIGHT / 2);
	m_painter.Outline(m_sign, LINE, 1, HEIGHT / 2);
	m_painter.Disc(m_sign.x + PAD + DOT / 2, m_sign.CentreY(), DOT / 2, AMBER);
	m_painter.Write({m_sign.x + PAD + DOT + 10, m_sign.y, wide, HEIGHT}, text, TEXT_SMALL, WHITE);
}

void Pages::DrawHelp() {
	struct Hint {
		Control control;
		Text    text;
	};
	const int   f     = Focus();
	const auto* e     = f >= 0 ? &m_elements[static_cast<size_t>(f)] : nullptr;
	const bool  panel = OverTitle();
	const bool  tabs  = m_page == Page::Systems || m_page == Page::Library || m_page == Page::Settings;
	const bool  asked = m_question != Question::None;
	const bool  swaps = State().settings.swaps_buttons;
	const float y     = panel && !asked ? m_view.Bottom() - 32 : m_height - BOTTOM / 2;
	float       x     = panel && !asked ? m_view.x + 24 : MARGIN;
	if (!panel && HasHelp() && m_question != Question::Starting) {
		m_painter.Line(0, m_height - BOTTOM, m_width, m_height - BOTTOM, LINE, 1);
	}
	if (m_by == By::Pad && tabs && !asked) { // beside what they turn
		float right = 0;
		for (const auto& t: m_elements) {
			right = t.act == Act::GoTo ? std::max(right, t.rect.Right()) : right;
		}
		const float middle = m_elements[0].rect.CentreY();
		m_painter.Button(m_elements[0].rect.x - 10 - m_painter.ButtonWidth(Control::TabBefore, m_by, m_pad, swaps), middle, Control::TabBefore, m_by, m_pad, swaps);
		m_painter.Button(right + 10, middle, Control::TabNext, m_by, m_pad, swaps);
	}
	if (HasHelp()) {
		std::vector<Hint> hints;
		if (e != nullptr && e->enabled && e->act != Act::Leave) { // (which "Back" says already)
			hints.push_back(e->act == Act::Change ? Hint {Control::Sideways, Text::Change} : Hint {Control::Press, e->verb});
		}
		if (e != nullptr && e->unpairs) {
			hints.push_back({Control::Erase, Text::Unpair});
		}
		hints.push_back({Control::Back, m_page != Page::Systems || asked ? Text::Back : Text::Quit});
		if (m_by == By::Pad && !m_typed.empty() && !asked) {
			hints.push_back({Control::Erase, Text::Erase});
		}
		if (m_by == By::Keys && tabs && !asked) {
			hints.push_back({Control::TabNext, Text::Tabs});
		}
		for (const auto& h: hints) {
			x += m_painter.Button(x, y, h.control, m_by, m_pad, swaps) + 10;
			const float w = m_painter.Width(Say(h.text), TEXT_SMALL) + 1;
			m_painter.Write({x, y - 14, w, 28}, Say(h.text), TEXT_SMALL, GREY);
			x += w + 30;
		}
	}
	if (m_tile_cut && e != nullptr && !HasHelp()) { // over the page, and only as wide as it is
		const float w     = std::min(m_painter.Width(e->text, TEXT_SMALL) + 1, m_width - 2 * MARGIN - 32);
		const Rect  badge = {m_width - MARGIN - w - 32, m_height - 42, w + 32, 34};
		m_painter.Fill(badge, PANEL, 17);
		m_painter.Outline(badge, LINE, 1, 17);
		m_painter.Write({badge.x + 16, badge.y, w, badge.h}, e->text, TEXT_SMALL, WHITE);
	} else if (m_tile_cut && e != nullptr) {
		m_painter.Write({x, y - 14, m_width - MARGIN - x, 28}, e->text, TEXT_SMALL, WHITE, Align::Right);
	}
}

} // namespace KytyLink
