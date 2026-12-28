#include "app/player/player.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>

namespace KytyLink {

bool FullscreenKeys::Take(const SDL_Event& event, SDL_Window* window) {
	switch (event.type) {
		case SDL_EVENT_KEY_DOWN: {
			const auto& key = event.key;
			if (key.key != SDLK_F11 && !((key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) && (key.mod & SDL_KMOD_ALT) != 0)) {
				return false;
			}
			if (key.repeat) {
				return true;
			}
			break;
		}
		case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
			if (event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) {
				m_holds = event.gbutton.which;
			}
			if (event.gbutton.button != SDL_GAMEPAD_BUTTON_LEFT_STICK || m_holds == 0 || m_holds != event.gbutton.which) {
				return false;
			}
			break;
		case SDL_EVENT_GAMEPAD_BUTTON_UP:
			if (event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK && m_holds == event.gbutton.which) {
				m_holds = 0;
			}
			return false;
		case SDL_EVENT_GAMEPAD_REMOVED:
			if (m_holds == event.gdevice.which) {
				m_holds = 0;
			}
			return false;
		default: return false;
	}
	SDL_SetWindowFullscreen(window, (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) == 0); // without a border, on the screen it is on
	return true;
}

} // namespace KytyLink
