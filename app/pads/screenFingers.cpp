#include "app/pads/screenFingers.h"

#include <algorithm>
#include <cmath>

namespace KytyLink {

namespace {
uint16_t Place(float part) {
	return static_cast<uint16_t>(std::lround(std::clamp(part, 0.0f, 1.0f) * 65535.0f));
}
} // namespace

bool ScreenFingers::IsUsed() const {
	return std::ranges::any_of(m_fingers, [](const Finger& f) { return f.id != 0 || f.pressed != 0; });
}

void ScreenFingers::Release(size_t i, PadForTitle& to) {
	const Finger was = m_fingers[i];
	m_fingers[i]     = {};
	to.ScreenTouch(i, false, Place(was.at_x), Place(was.at_y));
	if (was.pressed != 0 && std::ranges::none_of(m_fingers, [](const Finger& f) { return f.pressed != 0; })) {
		to.ScreenPress(false);
	}
}

void ScreenFingers::LetGo(PadForTitle& to) {
	for (size_t i = 0; i < m_fingers.size(); i++) {
		if (m_fingers[i].id != 0 || m_fingers[i].pressed != 0) {
			Release(i, to);
		}
	}
}

void ScreenFingers::Take(Phase phase, uint32_t finger, float x, float y, const Picture& picture, uint64_t now_us, PadForTitle& to) {
	if (picture.width <= 0 || picture.height <= 0) {
		return;
	}
	x = (x - picture.x) / picture.width;
	y = (y - picture.y) / picture.height;
	if (phase == Phase::Down) {
		if (x < 0 || x > 1 || y < 0 || y > 1) { // beside the picture is where a hand holds the device
			return;
		}
		for (size_t i = 0; i < m_fingers.size(); i++) {
			if (m_fingers[i].id == 0 && m_fingers[i].pressed != 0) { // the next tap before the last one's press is over
				Release(i, to);
			}
		}
		for (size_t i = 0; i < m_fingers.size(); i++) {
			if (m_fingers[i].id == 0 && to.ScreenTouch(i, true, Place(x), Place(y))) {
				m_fingers[i] = {.id = finger, .x = x, .y = y, .at_x = x, .at_y = y, .since = now_us};
				return;
			}
		}
		return;
	}
	const auto at = std::ranges::find(m_fingers, finger, &Finger::id);
	if (finger == 0 || at == m_fingers.end()) {
		return;
	}
	const auto i = static_cast<size_t>(at - m_fingers.begin());
	if (phase == Phase::Moves) {
		if (std::abs(x - at->x) + std::abs(y - at->y) > TAP) { // two fingers are one gesture
			std::ranges::for_each(m_fingers, [](Finger& f) { f.moved = f.moved || f.id != 0; });
		}
		at->at_x  = x;
		at->at_y  = y;
		to.ScreenTouch(i, true, Place(x), Place(y)); // (beyond the picture it is at the touch pad's edge)
	} else if (phase == Phase::Up && !at->moved && at->pressed == 0) {
		at->id      = 0;
		at->pressed = now_us + PRESS_US;
		to.ScreenPress(true);
	} else {
		Release(i, to);
	}
}

void ScreenFingers::Tick(uint64_t now_us, PadForTitle& to) {
	for (size_t i = 0; i < m_fingers.size(); i++) {
		Finger& f = m_fingers[i];
		if (f.pressed != 0 && now_us >= f.pressed) {
			Release(i, to);
		} else if (f.id != 0 && f.pressed == 0 && !f.moved && now_us >= f.since + TAP_US) {
			f.pressed = HOLDS;
			to.ScreenPress(true);
		}
	}
}

} // namespace KytyLink
