#include "app/headset/handMotion.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace KytyLink {

void HandMotion::Take(const ControllersNow& now, uint64_t now_us) {
	const int64_t before_ns = std::exchange(m_seen_ns, now.at_ns);
	const int64_t went_ns   = now.at_ns - before_ns;
	const bool    goes_on   = before_ns != 0 && now.at_ns != 0 && went_ns > 0 && went_ns <= BREAK_NS;
	m_at_us += goes_on ? static_cast<uint64_t>(now.at_ns / 1000 - before_ns / 1000) : now_us - m_now_us;
	m_now_us = now_us;
	for (size_t i = 0; i < m_hands.size(); i++) {
		m_hands[i].Take(now.hands[i], goes_on ? static_cast<float>(went_ns) / 1e9f : 0, now.other_seat);
	}
}

void HandMotion::Hand::Take(const ControllersNow::Hand& now, float went_s, bool other_seat) {
	turning = {};
	if (!now.points) {
		knows = false;
		return;
	}
	const Pose before = {points, {}};
	const Pose is     = {*now.points, {}};
	const bool knew   = std::exchange(knows, true) && !other_seat && went_s > 0;
	points            = *now.points;
	Vector3    turns  = {}; // about the seat's axes
	if (knew) {
		turns = TurnBetween(before, is);
		std::ranges::for_each(turns, [went_s](float& x) { x /= went_s; });
		turns = std::ranges::all_of(turns, [](const float& x) { return IsWithin(x, -MOST, MOST); }) ? turns : Vector3 {};
	}
	const auto into_own = Inverse(is).orientation;
	turning             = Turned(into_own, turns);
	pulls_up            = Turned(into_own, {0, GRAVITY, 0}); // (the seat is always upright)
}

PadState::Motion HandMotion::Of(size_t hand, bool rests) const {
	const auto& is = m_hands[hand];
	return {.at_us = static_cast<uint32_t>(m_at_us), .gyro = rests ? Vector3 {} : is.turning, .acceleration = is.pulls_up};
}

} // namespace KytyLink
