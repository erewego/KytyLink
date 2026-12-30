#include "app/ui/installPage.h"

#include "app/ui/look.h"

#include <algorithm>

extern const unsigned char ROBOTO[];
extern const size_t        ROBOTO_BYTES;

namespace KytyLink {

namespace {
constexpr uint64_t SETTLE_US = 400'000;
constexpr float    EDGE      = 48;
constexpr float    LINE_HIGH = 44;
constexpr float    BUTTON    = 60;
} // namespace

InstallPage::InstallPage() {
	ImGuiContext* before = ImGui::GetCurrentContext();
	m_context.reset(ImGui::CreateContext());
	ImGui::SetCurrentContext(m_context.get());
	auto& io       = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.LogFilename = nullptr;
	ImFontConfig config;
	config.FontDataOwnedByAtlas = false;
	m_font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(ROBOTO), static_cast<int>(ROBOTO_BYTES), Style::TEXT, &config);
	ImGui::SetCurrentContext(before);
}

InstallPage::~InstallPage() {
	if (ImGui::GetCurrentContext() == m_context.get()) {
		ImGui::SetCurrentContext(nullptr);
	}
}

int InstallPage::Take(const PageEvent& e) {
	const int count = static_cast<int>(m_buttons.size());
	const int under = static_cast<int>(std::ranges::find_if(m_buttons, [&](const Rect& r) { return r.Holds(e.x, e.y); }) - m_buttons.begin());
	int       press = -1;
	switch (e.kind) {
		case PageEvent::Kind::Move:
			if (e.down && count > 0) {
				m_focus = std::clamp(m_focus + (e.direction == Direction::Right || e.direction == Direction::Down ? 1 : -1), 0, count - 1);
			}
			break;
		case PageEvent::Kind::Point: m_focus = under < count ? under : m_focus; break;
		case PageEvent::Kind::PointerPress: press = under < count ? under : -1; break;
		case PageEvent::Kind::Press: press = m_focus < count ? m_focus : -1; break;
		case PageEvent::Kind::Back: press = count > 0 ? 0 : -1; break;
		default: break;
	}
	return m_now >= m_ready ? press : -1;
}

ImDrawData* InstallPage::Frame(int width, int height, uint64_t now_us, const Shown& shown) {
	using namespace Style;
	ImGui::SetCurrentContext(m_context.get());
	const auto w  = static_cast<float>(std::clamp(width, 64, 16384));
	const auto h  = static_cast<float>(std::clamp(height, 64, 16384));
	auto&      io = ImGui::GetIO();
	io.DisplaySize = {w, h};
	io.DeltaTime   = 1.0f / 60;
	m_now          = std::max(m_now, now_us);
	ImGui::NewFrame();
	const float scale = std::min(w / WIDTH, h / HEIGHT);
	const float wide  = w / scale;
	const float high  = h / scale;
	auto&       p     = m_painter;
	p.Begin(ImGui::GetBackgroundDrawList(), m_font, scale);
	p.Fill({0, 0, wide, high}, GROUND);
	p.Mark({EDGE, EDGE, 56, 56});
	p.Write({EDGE + 76, EDGE, wide - 2 * EDGE - 76, 56}, shown.head, TEXT_HEAD, WHITE);

	float y = EDGE + 56 + 28;
	for (const auto& line: shown.lines) {
		const float x = EDGE + 14;
		const float m = y + LINE_HIGH / 2;
		if (line.mark == Mark::Turns) {
			p.Turning(x, m, 11, m_now);
		} else if (line.mark == Mark::Tick) {
			p.Line(x - 9, m, x - 2, m + 7, ACCENT, 3);
			p.Line(x - 2, m + 7, x + 10, m - 7, ACCENT, 3);
		} else if (line.mark == Mark::Fault) {
			p.Disc(x, m, 6, AMBER);
		}
		p.Write({EDGE + 44, y, wide - 2 * EDGE - 44, LINE_HIGH}, line.text, TEXT, line.mark == Mark::Fault ? AMBER : WHITE);
		y += LINE_HIGH;
	}
	p.Write({EDGE, y + 14, wide - 2 * EDGE, 3 * 1.2f * TEXT}, shown.next, TEXT, WHITE, Align::Left, 3);

	if (m_buttons.size() != shown.buttons.size()) {
		m_focus = 0;
		m_ready = m_now + SETTLE_US;
	}
	m_buttons.clear();
	float x = EDGE;
	for (size_t i = 0; i < shown.buttons.size(); i++) {
		const Rect r = {x, high - EDGE - BUTTON, p.Width(shown.buttons[i], TEXT) + 64, BUTTON};
		p.Fill(r, RAISED, ROUND);
		if (static_cast<int>(i) == m_focus) {
			p.Fill(r, FOCUS, ROUND);
			p.Outline(r, ACCENT, FOCUS_LINE, ROUND);
		}
		p.Write(r, shown.buttons[i], TEXT, WHITE, Align::Middle);
		m_buttons.push_back({r.x / wide, r.y / high, r.w / wide, r.h / high});
		x = r.Right() + 16;
	}
	ImGui::Render();
	return ImGui::GetDrawData();
}

} // namespace KytyLink
