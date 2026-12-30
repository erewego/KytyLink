#include "app/pads/padForTitle.h"

namespace KytyLink {

void PadForTitle::Button(PadButton b, bool down) {
	if (static_cast<size_t>(b) >= PAD_BUTTONS || down == IsDown(b)) {
		return;
	}
	m_down ^= 1u << static_cast<uint32_t>(b);
	if (m_to_title && down && b == PadButton::Back && IsDown(PadButton::LeftShoulder) && IsDown(PadButton::RightShoulder) && !IsDown(PadButton::Start) &&
	    !IsDown(PadButton::Guide)) {
		m_chord = true;
		LetGo();
		return;
	}
	// What was not given to the title when it was pressed is not there for it, so letting it go changes nothing.
	if (b == PadButton::Touchpad && m_screen_press) {
		m_given = down;
	} else if (!down || m_to_title) {
		m_state.Set(b, down);
	}
}

bool PadForTitle::ScreenTouch(size_t finger, bool down, uint16_t x, uint16_t y) {
	if (finger >= m_by_screen.size() || !m_to_title || (!m_by_screen[finger] && (!down || m_state.touches[finger].down))) {
		return false;
	}
	m_by_screen[finger] = down;
	m_state.SetTouch(finger, down, x, y);
	return true;
}

void PadForTitle::ScreenPress(bool down) {
	if (down == m_screen_press || !m_to_title) {
		return;
	}
	m_screen_press = down;
	if (down) {
		m_given = m_state.IsHeld(PadButton::Touchpad);
	}
	m_state.Set(PadButton::Touchpad, down || m_given);
}

void PadForTitle::Touch(size_t finger, bool down, uint16_t x, uint16_t y) {
	if (finger >= m_touched.size()) {
		return;
	}
	const bool begins = down && !m_touched[finger];
	m_touched[finger] = down;
	if (!m_by_screen[finger] && (m_state.touches[finger].down || (begins && m_to_title))) {
		m_state.SetTouch(finger, down, x, y);
	}
}

void PadForTitle::Sticks(const std::array<int16_t, 4>& sticks) {
	m_sticks       = sticks;
	m_state.sticks = m_to_title ? sticks : std::array<int16_t, 4> {};
}

void PadForTitle::Triggers(const std::array<uint16_t, 2>& triggers) {
	m_triggers = triggers;
	for (size_t i = 0; i < triggers.size(); i++) {
		m_trigger_waits[i]  = m_trigger_waits[i] && triggers[i] >= TRIGGER_FREE;
		m_state.triggers[i] = m_to_title && !m_trigger_waits[i] ? triggers[i] : uint16_t {0};
	}
}

void PadForTitle::Moved(const PadState::Motion& motion) {
	if (m_to_title) {
		m_state.motion = motion;
	}
}

void PadForTitle::ToTitle(bool to_title) {
	if (to_title == m_to_title) {
		return;
	}
	m_to_title = to_title;
	LetGo();
	for (size_t i = 0; i < m_state.touches.size(); i++) {
		m_state.SetTouch(i, false, m_state.touches[i].x, m_state.touches[i].y);
	}
	m_by_screen    = {};
	m_screen_press = false;
	m_state.motion.reset();
	m_trigger_waits = {true, true};
	Sticks(m_sticks);
	Triggers(m_triggers);
}

void PadForTitle::Restart() {
	const auto battery = m_state.battery;
	m_state            = {};
	m_state.battery    = battery;
	m_trigger_waits    = {true, true};
	m_by_screen        = {};
	m_screen_press     = false;
	Sticks(m_sticks);
	Triggers(m_triggers);
}

void PadForTitle::LetGo() {
	for (size_t i = 0; i < PAD_BUTTONS; i++) {
		m_state.Set(static_cast<PadButton>(i), false);
	}
}

} // namespace KytyLink
