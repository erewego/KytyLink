#ifndef KYTYLINK_APP_UI_INSTALLPAGE_H_
#define KYTYLINK_APP_UI_INSTALLPAGE_H_

#include "app/ui/events.h"
#include "app/ui/painter.h"

#include <imgui.h>

#include <memory>
#include <string>
#include <vector>

namespace KytyLink {

// The page of "kytylink --install" and "--remove", which come before the app's own pages and without them: a few lines, and buttons below. Events in, triangles out, as Pages.
class InstallPage {
public:
	enum class Mark : uint8_t { None, Turns, Tick, Fault };
	struct Line {
		Mark        mark = Mark::None;
		std::string text;
	};
	struct Shown {
		std::string              head;
		std::vector<Line>        lines;
		std::string              next;    // what the player does now, up to three lines of it
		std::vector<std::string> buttons; // the first one has the focus, and is what Back does: the one that changes nothing
	};

	// Of its window; it looks the same at any size of about this shape.
	static constexpr int WIDTH  = 880;
	static constexpr int HEIGHT = 500;

	InstallPage();
	~InstallPage();
	InstallPage(const InstallPage&)            = delete;
	InstallPage& operator=(const InstallPage&) = delete;

	[[nodiscard]] ImGuiContext* Context() const { return m_context.get(); }

	// The button that this presses, else -1. Back is the first one.
	int         Take(const PageEvent& event);
	ImDrawData* Frame(int width, int height, uint64_t now_us, const Shown& shown);

	[[nodiscard]] const std::vector<std::string>& Cut() const { return m_painter.Cut(); }
	[[nodiscard]] const std::vector<Rect>&        Buttons() const { return m_buttons; } // where they are, from 0 to 1

private:
	struct EndContext {
		void operator()(ImGuiContext* c) const { ImGui::DestroyContext(c); }
	};
	std::unique_ptr<ImGuiContext, EndContext> m_context;
	ImFont*                                   m_font = nullptr;
	Painter                                   m_painter;
	std::vector<Rect>                         m_buttons;
	int                                       m_focus  = 0;
	uint64_t                                  m_now    = 0;
	uint64_t                                  m_ready  = 0; // presses count from here on: not one that was for what stood there before
};

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_INSTALLPAGE_H_
