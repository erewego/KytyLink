#ifndef KYTYLINK_APP_PADS_KEYBOARDPAD_H_
#define KYTYLINK_APP_PADS_KEYBOARDPAD_H_

#include "app/pads/padForTitle.h"

#include <SDL3/SDL_scancode.h>

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace KytyLink {

// Keyboard and mouse as a pad, for a player without one. The layout is fixed, by the places of the keys and not by their letters: the left hand walks
// with WASD, the mouse is the right stick and its two buttons are the triggers.
class KeyboardPad {
public:
	struct Row {
		std::string does;
		std::string key;
	};
	// For the settings page, in a word or two each, with the letters of the player's own keyboard. The window's thread.
	static std::vector<Row> Layout();

	void Key(SDL_Scancode key, bool down);
	void MouseButton(uint8_t button, bool down); // SDL's numbers
	void MouseMoved(float x, float y);
	void Tick(uint64_t now_us);
	void ToTitle(bool to_title);

	// Whether something of it was pressed for the title since the last LetGo: before that there is no such pad for the host.
	[[nodiscard]] bool Used() const { return m_used; }
	void               LetGo(); // a pad is there: this one is not used any more

	static bool IsPanelKey(SDL_Scancode key) { return key == SDL_SCANCODE_ESCAPE; } // what the chord is on a pad

	PadForTitle& Pad() { return m_pad; }

private:
	static constexpr uint64_t LOOK_US = 8000; // how the mouse moves is looked at each time so long, since it tells it in steps

	void UpdateStick();

	PadForTitle             m_pad;
	bool                    m_to_title = false;
	std::array<bool, 4>     m_walks    = {}; // up, left, down, right
	std::array<int16_t, 4>  m_sticks   = {};
	std::array<uint16_t, 2> m_triggers = {};
	bool                    m_used     = false;
	std::array<float, 2>    m_moved    = {}; // since m_looked_at
	std::array<float, 2>    m_speed    = {}; // pixels in a second
	uint64_t                m_looked_at = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_KEYBOARDPAD_H_
