#include "app/pads/motors.h"

#include <algorithm>

namespace KytyLink {

namespace {

// Below the one only the heavy motor turns, above the other only the light one.
constexpr float LOW_HZ  = 80;
constexpr float HIGH_HZ = 200;

uint16_t Strength(float x) {
	return static_cast<uint16_t>(std::clamp(x, 0.0f, 1.0f) * 65535.0f + 0.5f);
}

} // namespace

Motors MotorsFor(const PadEffects& effects, bool haptics) {
	Motors m {effects.low_motor, effects.high_motor};
	if (haptics) {
		for (const auto& side: effects.haptics) {
			const bool  both = side.hz <= 0; // as the pad likes
			const float up   = std::clamp((side.hz - LOW_HZ) / (HIGH_HZ - LOW_HZ), 0.0f, 1.0f);
			m.low            = std::max(m.low, Strength(side.strength * (both ? 1 : 1 - up)));
			m.high           = std::max(m.high, Strength(side.strength * (both ? 1 : up)));
		}
	}
	return m;
}

} // namespace KytyLink
