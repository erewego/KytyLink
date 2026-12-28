#include "app/pads/keyboardPad.h"

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace KytyLink {

namespace {

struct Place {
	const char*  does;
	SDL_Scancode key;
	PadButton    button;
};
constexpr std::array<Place, 16> PLACES {{
    {"Cross", SDL_SCANCODE_SPACE, PadButton::South},
    {"Circle", SDL_SCANCODE_C, PadButton::East},
    {"Square", SDL_SCANCODE_R, PadButton::West},
    {"Triangle", SDL_SCANCODE_F, PadButton::North},
    {"L1", SDL_SCANCODE_Q, PadButton::LeftShoulder},
    {"R1", SDL_SCANCODE_E, PadButton::RightShoulder},
    {"L3", SDL_SCANCODE_LSHIFT, PadButton::LeftStick},
    {"R3", SDL_SCANCODE_V, PadButton::RightStick},
    {"Up", SDL_SCANCODE_UP, PadButton::Up},
    {"Down", SDL_SCANCODE_DOWN, PadButton::Down},
    {"Left", SDL_SCANCODE_LEFT, PadButton::Left},
    {"Right", SDL_SCANCODE_RIGHT, PadButton::Right},
    {"Touchpad", SDL_SCANCODE_TAB, PadButton::Touchpad},
    {"Options", SDL_SCANCODE_RETURN, PadButton::Start},
    {"Share", SDL_SCANCODE_BACKSPACE, PadButton::Back},
    {"PS", SDL_SCANCODE_HOME, PadButton::Guide},
}};
constexpr std::array<SDL_Scancode, 4> WALK {SDL_SCANCODE_W, SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D};

constexpr float FULL       = 32767;
constexpr float SLANTED    = 0.7071f; // both ways at once is no faster, as on a pad
constexpr float FULL_SPEED = 1600;    // pixels in a second
constexpr float REST_SPEED = 8;
constexpr float LEAST      = 0.2f; // titles do nothing for less
constexpr float KEEP       = 0.5f; // of the last look

std::string Name(SDL_Scancode key) {
	return SDL_GetKeyName(SDL_GetKeyFromScancode(key, SDL_KMOD_NONE, false));
}

} // namespace

std::vector<KeyboardPad::Row> KeyboardPad::Layout() {
	std::string walk;
	for (const SDL_Scancode key: WALK) {
		walk += (walk.empty() ? "" : " ") + Name(key);
	}
	std::vector<Row> rows {{"Left stick", walk}, {"Right stick", "Mouse"}, {"L2", "Right button"}, {"R2", "Left button"}};
	for (const Place& p: PLACES) {
		rows.push_back({p.does, Name(p.key)});
	}
	rows.push_back({"Panel", Name(SDL_SCANCODE_ESCAPE)});
	return rows;
}

void KeyboardPad::Key(SDL_Scancode key, bool down) {
	if (const auto walk = std::ranges::find(WALK, key); walk != WALK.end()) {
		m_used                                            = m_used || (down && m_to_title);
		m_walks[static_cast<size_t>(walk - WALK.begin())] = down;
		const int   x   = (m_walks[3] ? 1 : 0) - (m_walks[1] ? 1 : 0);
		const int   y   = (m_walks[2] ? 1 : 0) - (m_walks[0] ? 1 : 0);
		const float far = FULL * (x != 0 && y != 0 ? SLANTED : 1.0f);
		m_sticks[0]     = static_cast<int16_t>(static_cast<float>(x) * far);
		m_sticks[1]     = static_cast<int16_t>(static_cast<float>(y) * far);
		m_pad.Sticks(m_sticks);
	}
	if (const auto place = std::ranges::find(PLACES, key, &Place::key); place != PLACES.end()) {
		m_used = m_used || (down && m_to_title);
		m_pad.Button(place->button, down);
	}
}

void KeyboardPad::MouseButton(uint8_t button, bool down) {
	if (button == SDL_BUTTON_LEFT || button == SDL_BUTTON_RIGHT) {
		m_used                                        = m_used || (down && m_to_title);
		m_triggers[button == SDL_BUTTON_LEFT ? 1 : 0] = down ? static_cast<uint16_t>(FULL) : uint16_t {0};
		m_pad.Triggers(m_triggers);
	}
}

void KeyboardPad::MouseMoved(float x, float y) {
	// Not `used`: a hand on the mouse is not yet a player.
	m_moved[0] += x;
	m_moved[1] += y;
}

void KeyboardPad::Tick(uint64_t now_us) {
	if (now_us < m_looked_at + LOOK_US) {
		return;
	}
	const float seconds = static_cast<float>(std::min<uint64_t>(now_us - m_looked_at, 100000)) / 1e6f;
	m_looked_at         = now_us;
	for (size_t i = 0; i < m_speed.size(); i++) {
		m_speed[i] = m_speed[i] * KEEP + std::exchange(m_moved[i], 0.0f) / seconds * (1 - KEEP);
	}
	UpdateStick();
}

void KeyboardPad::UpdateStick() {
	const float speed = std::hypot(m_speed[0], m_speed[1]);
	if (speed < REST_SPEED) {
		m_speed = {};
	}
	const float far  = speed < REST_SPEED ? 0 : (LEAST + (1 - LEAST) * std::min(speed / FULL_SPEED, 1.0f)) * FULL / speed;
	const auto  x    = static_cast<int16_t>(std::clamp(m_speed[0] * far, -FULL, FULL));
	const auto  y    = static_cast<int16_t>(std::clamp(m_speed[1] * far, -FULL, FULL));
	if (x != m_sticks[2] || y != m_sticks[3]) {
		m_sticks[2] = x;
		m_sticks[3] = y;
		m_pad.Sticks(m_sticks);
	}
}

void KeyboardPad::ToTitle(bool to_title) {
	m_to_title = to_title;
	m_pad.ToTitle(to_title);
}

void KeyboardPad::LetGo() {
	const bool to_title = m_to_title;
	*this               = {};
	ToTitle(to_title);
}

} // namespace KytyLink
