#ifndef KYTYLINK_APP_UI_SDLEVENTS_H_
#define KYTYLINK_APP_UI_SDLEVENTS_H_

#include "app/pads/fingerMouse.h"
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
	void Closed(std::vector<PageEvent>& out); // after each round of Take: what a pad held that the app has closed since then is let go of, for SDL says nothing of that
	void NoFinger() { m_finger = 0; }         // the one that is down is not, and is none for them until it comes down again
	[[nodiscard]] PadLook Look() const { return m_look; } // of the pad that was pressed last, or came
	// Options is held for OPTIONS_HOLD_US: once each time it is pressed.
	bool TakeHeld(uint64_t now_us);
	void FingersAsMouse(bool may) { m_finger_mouse.Begin(may); } // the system makes a mouse of them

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
		uint32_t        moves     = 0; // which of the four are down
		uint64_t        options   = 0; // since when Options is, by NowUs; 0: it is not, or it was taken
	};

	Pad& Find(SDL_JoystickID id);
	void TakeKey(const SDL_KeyboardEvent& e, std::vector<PageEvent>& out);
	void TakeButton(const SDL_GamepadButtonEvent& e, std::vector<PageEvent>& out);
	void TakeStick(const SDL_GamepadAxisEvent& e, std::vector<PageEvent>& out);
	void TakeFinger(Uint32 type, SDL_FingerID finger, float x, float y, std::vector<PageEvent>& out);
	bool TakeAsFinger(FingerMouse::Is is, float x, float y, std::vector<PageEvent>& out); // false: a mouse did that

	std::vector<Pad> m_pads;
	PadLook          m_look   = PadLook::Xbox;
	bool             m_swaps  = false;
	FingerMouse      m_finger_mouse;
	SDL_FingerID     m_finger = 0; // the one that is down; 0: none
	bool             m_drags  = false;
	float            m_down_x = 0;
	float            m_down_y = 0;
	float            m_last_y = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_SDLEVENTS_H_
