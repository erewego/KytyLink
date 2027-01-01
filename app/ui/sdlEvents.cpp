#include "app/ui/sdlEvents.h"

#include "transport/sleeper.h"

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_touch.h>

#include <algorithm>
#include <cmath>

namespace KytyLink {

namespace {
constexpr float  WHEEL       = 0.15f; // of a page for a notch
constexpr float  KEY_PAGE    = 0.7f;
constexpr float  STICK_ON    = 0.55f;
constexpr float  STICK_OFF   = 0.35f; // less, or it would flicker at the edge
constexpr float  STICK_REST  = 0.2f;
constexpr float  STICK_SPEED = 1.5f;  // pages in a second
constexpr float  TAP         = 0.02f; // a finger that moves further is dragging
constexpr Uint16 VALVE       = 0x28de;

PageEvent& Event(std::vector<PageEvent>& out, PageEvent::Kind kind, By by) {
	auto& e = out.emplace_back();
	e.kind  = kind;
	e.by    = by;
	return e;
}

float Axis(Sint16 value) {
	return std::max(static_cast<float>(value) / 32767.0f, -1.0f);
}

// The names on the pad itself, also when Steam Input stands between.
PadLook KindOf(SDL_JoystickID id, SDL_GamepadType type) {
	if (SDL_GetGamepadVendorForID(id) == VALVE) {
		return PadLook::Steam;
	}
	switch (type) {
		case SDL_GAMEPAD_TYPE_PS3:
		case SDL_GAMEPAD_TYPE_PS4:
		case SDL_GAMEPAD_TYPE_PS5: return PadLook::PlayStation;
		case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
		case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
		case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
		case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
		case SDL_GAMEPAD_TYPE_GAMECUBE: return PadLook::Nintendo;
		default: return PadLook::Xbox;
	}
}
} // namespace

SdlEvents::Pad& SdlEvents::Find(SDL_JoystickID id) {
	const auto at = std::find_if(m_pads.begin(), m_pads.end(), [id](const Pad& p) { return p.id == id; });
	if (at != m_pads.end()) {
		return *at;
	}
	auto& pad = m_pads.emplace_back();
	pad.id    = id;
	pad.type  = SDL_GetRealGamepadTypeForID(id);
	pad.kind  = KindOf(id, pad.type);
	return pad;
}

void SdlEvents::Take(const SDL_Event& e, int width, int height, std::vector<PageEvent>& out) {
	const float w = 1.0f / static_cast<float>(std::max(width, 1));
	const float h = 1.0f / static_cast<float>(std::max(height, 1));
	switch (e.type) {
		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP: TakeKey(e.key, out); break;
		case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
		case SDL_EVENT_GAMEPAD_BUTTON_UP: TakeButton(e.gbutton, out); break;
		case SDL_EVENT_GAMEPAD_AXIS_MOTION: TakeStick(e.gaxis, out); break;
		case SDL_EVENT_GAMEPAD_ADDED: m_look = KindOf(e.gdevice.which, SDL_GetRealGamepadTypeForID(e.gdevice.which)); break;
		case SDL_EVENT_GAMEPAD_REMOVED:
			std::erase_if(m_pads, [&](const Pad& p) { return p.id == e.gdevice.which; });
			m_look = !m_pads.empty() ? m_pads.back().kind : m_look;
			Event(out, PageEvent::Kind::LetGo, By::Pad);
			break;
		case SDL_EVENT_WINDOW_FOCUS_LOST:
			for (auto& p: m_pads) {
				p.held    = false;
				p.scroll  = 0;
				p.options = 0;
			}
			LetGo(out);
			break;
		case SDL_EVENT_WINDOW_MOUSE_LEAVE: Event(out, PageEvent::Kind::PointerGone, By::Pointer); break;
		case SDL_EVENT_MOUSE_MOTION:
			if (e.motion.which != SDL_TOUCH_MOUSEID && // SDL's mouse for a finger: the finger comes itself
			    !TakeAsFinger(m_finger_mouse.Moved(e.motion.x * w, e.motion.y * h, (e.motion.state & SDL_BUTTON_LMASK) != 0, e.motion.timestamp / 1000), e.motion.x * w, e.motion.y * h, out)) {
				auto& to = Event(out, PageEvent::Kind::Point, By::Pointer);
				to.x     = e.motion.x * w;
				to.y     = e.motion.y * h;
			}
			break;
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP: {
			const bool  down = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
			const float x    = e.button.x * w;
			const float y    = e.button.y * h;
			if (e.button.which == SDL_TOUCH_MOUSEID || TakeAsFinger(m_finger_mouse.Button(e.button.button == SDL_BUTTON_LEFT, down, x, y, e.button.timestamp / 1000), x, y, out) || !down) {
				break;
			}
			if (e.button.button == SDL_BUTTON_LEFT) {
				auto& to = Event(out, PageEvent::Kind::PointerPress, By::Pointer);
				to.x     = x;
				to.y     = y;
			} else if (e.button.button == SDL_BUTTON_RIGHT || e.button.button == SDL_BUTTON_X1) {
				Event(out, PageEvent::Kind::Back, By::Pointer);
			}
			break;
		}
		case SDL_EVENT_MOUSE_WHEEL:
			if (e.wheel.which != SDL_TOUCH_MOUSEID) {
				Event(out, PageEvent::Kind::Scroll, By::Pointer).y = -e.wheel.y * WHEEL;
			}
			break;
		case SDL_EVENT_FINGER_DOWN:
		case SDL_EVENT_FINGER_MOTION:
		case SDL_EVENT_FINGER_UP:
		case SDL_EVENT_FINGER_CANCELED: TakeFinger(e.type, e.tfinger.fingerID, e.tfinger.x, e.tfinger.y, out); break;
		default: break;
	}
}

// (The sticks stay as they are: one that is still pushed afterwards is no new push.)
void SdlEvents::LetGo(std::vector<PageEvent>& out) {
	m_finger = 0;
	Event(out, PageEvent::Kind::LetGo, By::Keys);
}

void SdlEvents::Closed(std::vector<PageEvent>& out) {
	if (std::erase_if(m_pads, [](const Pad& p) { return (p.held || p.scroll != 0 || p.moves != 0) && SDL_GetGamepadFromID(p.id) == nullptr; }) != 0) {
		Event(out, PageEvent::Kind::LetGo, By::Pad);
	}
}

void SdlEvents::TakeKey(const SDL_KeyboardEvent& e, std::vector<PageEvent>& out) {
	using Kind       = PageEvent::Kind;
	const auto  move = [&](Direction direction) {
		if (!e.repeat) { // the pages repeat by themselves, the same for all
			auto& to     = Event(out, Kind::Move, By::Keys);
			to.direction = direction;
			to.down      = e.down;
		}
	};
	switch (e.key) {
		case SDLK_LEFT: move(Direction::Left); return;
		case SDLK_RIGHT: move(Direction::Right); return;
		case SDLK_UP: move(Direction::Up); return;
		case SDLK_DOWN: move(Direction::Down); return;
		default: break;
	}
	if (!e.down) {
		return;
	}
	switch (e.key) {
		case SDLK_RETURN:
		case SDLK_KP_ENTER:
		case SDLK_SPACE:
			if (!e.repeat && (e.mod & SDL_KMOD_ALT) == 0) { // (Alt and Enter: the window's)
				Event(out, Kind::Press, By::Keys);
			}
			return;
		case SDLK_ESCAPE:
		case SDLK_AC_BACK:
			if (!e.repeat) {
				Event(out, Kind::Back, By::Keys);
			}
			return;
		case SDLK_TAB:
			if (!e.repeat && (e.mod & (SDL_KMOD_ALT | SDL_KMOD_CTRL)) == 0) {
				Event(out, Kind::Tab, By::Keys).down = (e.mod & SDL_KMOD_SHIFT) == 0;
			}
			return;
		case SDLK_PAGEUP: Event(out, Kind::Scroll, By::Keys).y = -KEY_PAGE; return;
		case SDLK_PAGEDOWN: Event(out, Kind::Scroll, By::Keys).y = KEY_PAGE; return;
		case SDLK_BACKSPACE: Event(out, Kind::Text, By::Keys).character = '\b'; return;
		case SDLK_DELETE: Event(out, Kind::Text, By::Keys).character = DELETE_KEY; return;
		case SDLK_KP_PERIOD: Event(out, Kind::Text, By::Keys).character = '.'; return;
		default: break;
	}
	if ((e.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) != 0) {
		return;
	}
	if (e.key >= SDLK_KP_1 && e.key <= SDLK_KP_0) {
		Event(out, Kind::Digit, By::Keys).character = static_cast<char>(e.key == SDLK_KP_0 ? '0' : '1' + (e.key - SDLK_KP_1));
		return;
	}
	// Digits first by the key alone: on a French keyboard they would need Shift.
	const SDL_Keycode typed = e.key >= SDLK_0 && e.key <= SDLK_9 && (e.mod & SDL_KMOD_SHIFT) == 0 ? e.key : SDL_GetKeyFromScancode(e.scancode, e.mod, false);
	if (typed >= SDLK_0 && typed <= SDLK_9) {
		Event(out, Kind::Digit, By::Keys).character = static_cast<char>(typed);
	} else if (typed > ' ' && typed < 127) {
		Event(out, Kind::Text, By::Keys).character = static_cast<char>(typed);
	}
}

void SdlEvents::TakeButton(const SDL_GamepadButtonEvent& e, std::vector<PageEvent>& out) {
	using Kind       = PageEvent::Kind;
	Pad&       pad   = Find(e.which);
	const auto event = [&](Kind kind) -> PageEvent& {
		auto& to = Event(out, kind, By::Pad);
		to.pad   = pad.kind;
		to.down  = e.down;
		return to;
	};
	m_look            = pad.kind;
	const auto button = static_cast<SDL_GamepadButton>(e.button);
	if (button >= SDL_GAMEPAD_BUTTON_DPAD_UP && button <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
		const uint32_t bit = 1u << static_cast<uint32_t>(button);
		pad.moves          = e.down ? pad.moves | bit : pad.moves & ~bit;
	}
	switch (button) {
		case SDL_GAMEPAD_BUTTON_DPAD_LEFT: event(Kind::Move).direction = Direction::Left; return;
		case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: event(Kind::Move).direction = Direction::Right; return;
		case SDL_GAMEPAD_BUTTON_DPAD_UP: event(Kind::Move).direction = Direction::Up; return;
		case SDL_GAMEPAD_BUTTON_DPAD_DOWN: event(Kind::Move).direction = Direction::Down; return;
		default: break;
	}
	if (button == SDL_GAMEPAD_BUTTON_START) {
		pad.options = e.down ? NowUs() : 0;
		return;
	}
	if (!e.down) {
		return;
	}
	if (button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER || button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) {
		event(Kind::Tab).down = button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER;
		return;
	}
	// Swapped, by its place, on every pad: the one on the right is Cross for the title too.
	if (m_swaps) {
		switch (button) {
			case SDL_GAMEPAD_BUTTON_EAST: event(Kind::Press); break;
			case SDL_GAMEPAD_BUTTON_SOUTH: event(Kind::Back); break;
			case SDL_GAMEPAD_BUTTON_NORTH: event(Kind::Text).character = '\b'; break;
			default: break;
		}
		return;
	}
	// By what is written on it: on a Nintendo pad "A" is on the right.
	switch (SDL_GetGamepadButtonLabelForType(pad.type, button)) {
		case SDL_GAMEPAD_BUTTON_LABEL_A:
		case SDL_GAMEPAD_BUTTON_LABEL_CROSS: event(Kind::Press); break;
		case SDL_GAMEPAD_BUTTON_LABEL_B:
		case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: event(Kind::Back); break;
		case SDL_GAMEPAD_BUTTON_LABEL_X:
		case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: event(Kind::Text).character = '\b'; break;
		default: break;
	}
}

bool SdlEvents::TakeHeld(uint64_t now_us) {
	bool is = false;
	for (auto& pad: m_pads) {
		if (pad.options != 0 && now_us >= pad.options + OPTIONS_HOLD_US) {
			pad.options = 0;
			is          = true;
		}
	}
	return is;
}

void SdlEvents::TakeStick(const SDL_GamepadAxisEvent& e, std::vector<PageEvent>& out) {
	Pad&        pad   = Find(e.which);
	const float value = Axis(e.value);
	if (e.axis == SDL_GAMEPAD_AXIS_RIGHTY) {
		const float speed = std::abs(value) > STICK_REST ? value * STICK_SPEED : 0;
		if (speed != pad.scroll) {
			pad.scroll = speed;
			auto& to   = Event(out, PageEvent::Kind::ScrollSpeed, By::Pad);
			to.pad     = pad.kind;
			to.y       = speed;
		}
		return;
	}
	if (e.axis != SDL_GAMEPAD_AXIS_LEFTX && e.axis != SDL_GAMEPAD_AXIS_LEFTY) {
		return;
	}
	(e.axis == SDL_GAMEPAD_AXIS_LEFTX ? pad.x : pad.y) = value;
	const float across    = std::abs(pad.x);
	const float down      = std::abs(pad.y);
	const bool  held      = std::max(across, down) > (pad.held ? STICK_OFF : STICK_ON);
	const auto  direction = across > down ? (pad.x < 0 ? Direction::Left : Direction::Right) : (pad.y < 0 ? Direction::Up : Direction::Down);
	const auto  move      = [&](Direction where, bool on) {
		auto& to     = Event(out, PageEvent::Kind::Move, By::Pad);
		to.pad       = pad.kind;
		to.direction = where;
		to.down      = on;
	};
	if (pad.held && (!held || direction != pad.direction)) {
		move(pad.direction, false);
	}
	if (held && (!pad.held || direction != pad.direction)) {
		move(direction, true);
	}
	pad.held      = held;
	pad.direction = direction;
}

bool SdlEvents::TakeAsFinger(FingerMouse::Is is, float x, float y, std::vector<PageEvent>& out) {
	using Is = FingerMouse::Is;
	if (is == Is::Mouse) {
		return false;
	}
	constexpr SDL_FingerID THE_ONE = 1; // (it makes a mouse of one only)
	TakeFinger(is == Is::Begins ? SDL_EVENT_FINGER_DOWN : is == Is::Moves ? SDL_EVENT_FINGER_MOTION : is == Is::Ends ? SDL_EVENT_FINGER_UP : SDL_EVENT_FINGER_CANCELED, THE_ONE, x, y, out);
	return true;
}

// A tap presses when the finger goes up; a finger that moves drags the page along.
void SdlEvents::TakeFinger(Uint32 type, SDL_FingerID finger, float x, float y, std::vector<PageEvent>& out) {
	const auto at = [&](PageEvent::Kind kind) {
		auto& to = Event(out, kind, By::Pointer);
		to.x     = x;
		to.y     = y;
	};
	if (type == SDL_EVENT_FINGER_DOWN) {
		if (m_finger == 0) {
			m_finger = finger;
			m_drags  = false;
			m_down_x = x;
			m_down_y = y;
			m_last_y = y;
		}
		return;
	}
	if (finger != m_finger || m_finger == 0) {
		return;
	}
	if (type == SDL_EVENT_FINGER_MOTION) {
		m_drags = m_drags || std::abs(x - m_down_x) + std::abs(y - m_down_y) > TAP;
		if (m_drags) {
			Event(out, PageEvent::Kind::Scroll, By::Pointer).y = m_last_y - y;
			m_last_y                                           = y;
		}
		return;
	}
	if (type == SDL_EVENT_FINGER_UP && !m_drags) {
		at(PageEvent::Kind::PointerPress);
	}
	Event(out, PageEvent::Kind::PointerGone, By::Pointer); // nothing points any more
	m_finger = 0;
}

} // namespace KytyLink
