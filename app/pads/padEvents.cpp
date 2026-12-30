#include "app/pads/padEvents.h"

#include "app/pads/screenFingers.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_touch.h>

#include <utility>

namespace KytyLink {

bool PadEvents::Begin() {
	m_watches = m_watches || SDL_AddEventWatch(Watch, this);
	return m_watches;
}

void PadEvents::End() {
	if (std::exchange(m_watches, false)) {
		SDL_RemoveEventWatch(Watch, this);
	}
}

std::span<const PadEvent> PadEvents::Take(bool& lost) {
	const std::lock_guard lock(m_mutex);
	lost = std::exchange(m_lost, false);
	const size_t          full = std::exchange(m_filling, m_filling ^ 1u);
	return std::span<const PadEvent>(m_events[full]).first(std::exchange(m_count, 0));
}

void PadEvents::Put(const PadEvent& event) {
	const std::lock_guard lock(m_mutex);
	if (m_count < MOST) {
		m_events[m_filling][m_count++] = event;
	} else {
		m_lost = true;
	}
}

bool PadEvents::Watch(void* self, SDL_Event* event) {
	using Kind    = PadEvent::Kind;
	auto&    to   = *static_cast<PadEvents*>(self);
	PadEvent e;
	switch (event->type) {
		case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
		case SDL_EVENT_GAMEPAD_BUTTON_UP:
			e.kind = Kind::Button;
			e.pad  = event->gbutton.which;
			e.code = event->gbutton.button;
			e.down = event->gbutton.down;
			break;
		case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
		case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
		case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
			e.kind   = Kind::Touch;
			e.pad    = event->gtouchpad.which;
			e.code   = static_cast<uint16_t>(event->gtouchpad.touchpad);
			e.finger = static_cast<uint8_t>(event->gtouchpad.finger);
			e.down   = event->type != SDL_EVENT_GAMEPAD_TOUCHPAD_UP;
			e.x      = event->gtouchpad.x;
			e.y      = event->gtouchpad.y;
			break;
		case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
			if (event->gsensor.sensor != SDL_SENSOR_GYRO && event->gsensor.sensor != SDL_SENSOR_ACCEL) {
				return true;
			}
			e.kind  = event->gsensor.sensor == SDL_SENSOR_GYRO ? Kind::Gyro : Kind::Acceleration;
			e.pad   = event->gsensor.which;
			e.at_us = (event->gsensor.sensor_timestamp != 0 ? event->gsensor.sensor_timestamp : event->gsensor.timestamp) / 1000;
			e.x     = event->gsensor.data[0];
			e.y     = event->gsensor.data[1];
			e.z     = event->gsensor.data[2];
			break;
		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP:
			// With Alt or the system's key it is the window's or the system's. Letting go always counts.
			if (event->key.repeat || (event->key.down && (event->key.mod & (SDL_KMOD_ALT | SDL_KMOD_GUI)) != 0)) {
				return true;
			}
			e.kind = Kind::Key;
			e.code = static_cast<uint16_t>(event->key.scancode);
			e.down = event->key.down;
			break;
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP:
			if (event->button.which == SDL_TOUCH_MOUSEID) {
				return true;
			}
			e.kind = Kind::MouseButton;
			e.code = event->button.button;
			e.down = event->button.down;
			e.x     = event->button.x;
			e.y     = event->button.y;
			e.at_us = event->button.timestamp / 1000;
			break;
		case SDL_EVENT_MOUSE_MOTION:
			if (event->motion.which == SDL_TOUCH_MOUSEID) {
				return true;
			}
			e.kind = Kind::MouseMoved;
			e.x    = event->motion.xrel;
			e.y    = event->motion.yrel;
			e.at_x  = event->motion.x;
			e.at_y  = event->motion.y;
			e.down  = (event->motion.state & SDL_BUTTON_LMASK) != 0;
			e.at_us = event->motion.timestamp / 1000;
			break;
		case SDL_EVENT_FINGER_DOWN:
		case SDL_EVENT_FINGER_MOTION:
		case SDL_EVENT_FINGER_UP:
		case SDL_EVENT_FINGER_CANCELED: {
			using Phase = ScreenFingers::Phase;
			if (event->tfinger.touchID == SDL_MOUSE_TOUCHID) {
				return true;
			}
			const auto type  = event->type;
			const auto phase = type == SDL_EVENT_FINGER_DOWN ? Phase::Down : type == SDL_EVENT_FINGER_MOTION ? Phase::Moves : type == SDL_EVENT_FINGER_UP ? Phase::Up : Phase::Gone;
			e.kind  = Kind::Finger;
			e.pad   = static_cast<uint32_t>(event->tfinger.fingerID);
			e.code  = static_cast<uint16_t>(phase);
			e.x     = event->tfinger.x;
			e.y     = event->tfinger.y;
			e.at_us = event->tfinger.timestamp / 1000;
			break;
		}
		case SDL_EVENT_GAMEPAD_ADDED:
		case SDL_EVENT_GAMEPAD_REMOVED:
		case SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED: e.kind = Kind::PadsChanged; break;
		case SDL_EVENT_AUDIO_DEVICE_ADDED:
		case SDL_EVENT_AUDIO_DEVICE_REMOVED:
		case SDL_EVENT_AUDIO_DEVICE_FORMAT_CHANGED: e.kind = Kind::SoundsChanged; break;
		default: return true;
	}
	to.Put(e);
	return true;
}

} // namespace KytyLink
