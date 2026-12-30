#include "app/headset/trackpad.h"

#include <algorithm>
#include <cmath>

namespace KytyLink {

namespace {

// For those that tell how hard: well above the weight of a finger. A click is 0 or 1.
constexpr float PRESSED = 0.65f;
constexpr float LET_GO  = 0.5f;

// A thumb that comes down in order to press has pressed by then, mostly. One that comes down to steer does not notice it, and one that moves so far does steer.
constexpr int64_t LANDS_NS = 100000000;
constexpr float   STEERS   = 0.2f;

} // namespace

Trackpad::Part Trackpad::PartAt(const TrackpadRule& rule, float x, float y) {
	if (std::hypot(x, y) < rule.middle || std::abs(y) < rule.steep * std::abs(x)) {
		return Part::Middle;
	}
	return y > 0 ? Part::Upper : Part::Lower;
}

Trackpad::Is Trackpad::Take(const TrackpadRule& rule, size_t hand, const Finger& finger, int64_t now_ns) {
	if (finger.on && (!m_on || (m_from_x == 0 && m_from_y == 0))) { // (nothing but 0: where it is comes a moment later)
		m_from_x = finger.x;
		m_from_y = finger.y;
	}
	if (finger.on && !m_on) {
		m_rests    = true;
		m_did      = false;
		m_since_ns = now_ns;
	}
	m_on = finger.on;
	if (finger.press < (m_pressed ? LET_GO : PRESSED)) {
		m_pressed.reset();
	} else if (!m_pressed) {
		m_pressed = PartAt(rule, finger.x, finger.y);
		m_did     = true;
	}
	if ((!m_did && now_ns - m_since_ns >= LANDS_NS) || std::hypot(finger.x - m_from_x, finger.y - m_from_y) >= STEERS) {
		m_rests = false;
	}

	Is is;
	if (rule.stick && finger.on && !m_rests) {
		const float most = std::max(rule.middle, std::hypot(finger.x, finger.y)); // (it is round: no further than 1 in any direction)
		is.stick_x       = finger.x / most;
		is.stick_y       = finger.y / most;
	}
	if (m_pressed) {
		const auto& of = *m_pressed == Part::Middle ? rule.middle_is : *m_pressed == Part::Lower ? rule.lower_is : rule.upper_is;
		is.button      = of[hand];
	}
	return is;
}

} // namespace KytyLink
