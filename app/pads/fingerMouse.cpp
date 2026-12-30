#include "app/pads/fingerMouse.h"

#include <cmath>
#include <utility>

namespace KytyLink {

FingerMouse::Is FingerMouse::Moved(float x, float y, bool held, uint64_t at_us) {
	if (!m_may) {
		return Is::Mouse;
	}
	const float far   = m_known ? std::abs(x - m_x) + std::abs(y - m_y) : 1.0f;
	const bool  rests = !m_known || at_us >= m_moved_at + REST_US;
	m_known           = true;
	m_x               = x;
	m_y               = y;
	m_moved_at        = at_us;
	if (m_down && held) {
		return Is::Moves;
	}
	const bool gone = std::exchange(m_down, false);
	if (!held && far > 0) {
		m_finger = m_finger && !m_moved; // it had moved already, and was not put down there
		m_jumped = rests && far >= JUMP;
		m_moved  = true;
	}
	return gone ? Is::Gone : Is::Mouse;
}

FingerMouse::Is FingerMouse::Button(bool left, bool down, float x, float y, uint64_t at_us) {
	if (!m_may || !left) {
		return Is::Mouse;
	}
	if (!down) {
		return std::exchange(m_down, false) ? Is::Ends : Is::Mouse;
	}
	const bool at_once = m_moved && at_us <= m_moved_at + TOGETHER_US;
	m_finger           = m_moved ? at_once && (m_jumped || m_finger) : m_finger;
	m_moved            = false;
	m_known            = true;
	m_x                = x;
	m_y                = y;
	m_moved_at         = at_us;
	m_down             = m_finger;
	return m_finger ? Is::Begins : Is::Mouse;
}

} // namespace KytyLink
