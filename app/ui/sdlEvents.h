#ifndef KYTYLINK_APP_UI_SDLEVENTS_H_
#define KYTYLINK_APP_UI_SDLEVENTS_H_

#include "app/ui/events.h"

#include <SDL3/SDL_events.h>

#include <vector>

namespace KytyLink {

// Makes the pages' events from SDL's: mouse, touch, keyboard and every pad that the app has opened.
class SdlEvents {
public:
	// Width and height: SDL_GetWindowSize, the measure of its mouse.
	void Swap(bool is) { m_swaps = is; } // Settings::swaps_buttons
	void Take(const SDL_Event& e, int width, int height, std::vector<PageEvent>& out);
	void LetGo(std::vector<PageEvent>& out); // what is held is not for the pages any more
	[[nodiscard]] PadLook Look() const { return m_look; } // of the pad that was pressed last, or came

private:
	struct Pad {
		SDL_JoystickID  id        = 0;
		SDL_GamepadType type      = SDL_GAMEPAD_TYPE_UNKNOWN;
		PadLook         kind      = PadLook::Xbox;
		float           x         = 0; // the left stick
		float           y         = 0;
		bool            held      = false; // it points somewhere:
		Direction       direction = Direction::Down;
		float           scroll    = 0; // the right one
	};

	Pad& Find(SDL_JoystickID id);
	void TakeKey(const SDL_KeyboardEvent& e, std::vector<PageEvent>& out);
	void TakeButton(const SDL_GamepadButtonEvent& e, std::vector<PageEvent>& out);
	void TakeStick(const SDL_GamepadAxisEvent& e, std::vector<PageEvent>& out);
	void TakeFinger(const SDL_TouchFingerEvent& e, std::vector<PageEvent>& out);

	std::vector<Pad> m_pads;
	PadLook          m_look   = PadLook::Xbox;
	bool             m_swaps  = false;
	SDL_FingerID     m_finger = 0; // the one that is down; 0: none
	bool             m_drags  = false;
	float            m_down_x = 0;
	float            m_down_y = 0;
	float            m_last_y = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_SDLEVENTS_H_
