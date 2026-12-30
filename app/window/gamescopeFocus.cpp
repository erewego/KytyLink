#include "app/window/gamescopeFocus.h"

#include <utility>

namespace KytyLink {

namespace {
constexpr uint32_t STEAM = 769; // gamescope's number for Steam's own window
} // namespace

void GamescopeFocus::Begin(std::unique_ptr<GamescopeRoot> root, const std::string& display) {
	End();
	m_root    = std::move(root);
	m_display = display;
}

InputOf GamescopeFocus::Look(uint32_t window) {
	if (m_root == nullptr) {
		return InputOf::App;
	}
	if (!m_root->Read(m_says)) {
		End();
		return InputOf::App;
	}
	const bool shown = m_says.window == window && m_says.display == m_display;
	m_known          = m_known || shown;
	if (!m_known || m_says.shown_app == 0) {
		return InputOf::App;
	}
	if (m_says.input_app != m_says.shown_app || m_says.input_app == STEAM) {
		return InputOf::Steam;
	}
	return shown ? InputOf::App : InputOf::Other;
}

} // namespace KytyLink
