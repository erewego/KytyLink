#ifndef KYTYLINK_APP_HEADSET_HANDDRIVE_H_
#define KYTYLINK_APP_HEADSET_HANDDRIVE_H_

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace KytyLink {

// What a title makes felt, for controllers with one plain motor in each hand, which do not follow a frequency. A knock becomes one push, only as long as
// the knock itself: what is a subtle tick on a DualSense (12 ms at full strength) would be a long buzz as a push of 45 ms. A push of 25 ms is felt from
// 0.77 on; what goes on runs far below that. All of these numbers were found by trying them in the hand: do not make them rounder.
class HandDrive {
public:
	struct Turn {
		float    strength = 0; // of the motor, from now on
		uint32_t us       = 0; // for so long at most
	};

	// `strength`: the strongest since the last call, 0 to 1.
	Turn Next(float strength, uint64_t now_us) {
		const double now = static_cast<double>(now_us) / 1000;
		const auto   dt  = static_cast<float>(std::clamp(now - m_last, 0.0, 100.0));
		m_last           = now;
		m_over           = m_over || strength < m_struck * 0.7f;
		if (strength > 0.10f && strength > m_trough * 1.8f + 0.06f && now - m_knock > APART_MS && (m_over || strength > m_struck * 1.3f)) {
			m_knock  = now;
			m_struck = strength;
			m_over   = false;
			m_push   = 0.50f + 0.30f * std::min(strength, 1.0f);
		}
		m_trough           = strength < m_trough ? strength : m_trough + (strength - m_trough) * (1.0f - std::exp(-dt / 110.0f));
		const double since = now - m_knock;
		m_struck           = std::max(m_struck, since < SHORT_MS ? strength : 0.0f);
		if (since < SHORT_MS || (since < LONG_MS && strength > m_struck * 0.7f)) {
			return {m_push, static_cast<uint32_t>(((since < SHORT_MS ? SHORT_MS : LONG_MS) - since) * 1000)};
		}
		if (since < APART_MS || m_trough < 0.02f) { // (a pause sets the push off, and its end is no hum)
			return {0, STEADY_US};
		}
		return {FLOOR + (CEILING - FLOOR) * std::pow(std::min(m_trough, 1.0f), 0.7f), STEADY_US};
	}

private:
	static constexpr double   SHORT_MS  = 25; // a push
	static constexpr double   LONG_MS   = 45; // one of a knock that lasts
	static constexpr double   APART_MS  = 66; // from one to the next, at least
	static constexpr uint32_t STEADY_US = 40000;
	static constexpr float    FLOOR     = 0.18f; // of what goes on
	static constexpr float    CEILING   = 0.35f;

	float  m_trough = 0;     // how low it has been lately: a knock stands out from that, and it is what goes on
	double m_last   = 0;     // ms
	double m_knock  = -1000; // when the last one began
	float  m_push   = 0;
	float  m_struck = 0;
	bool   m_over   = true;  // it has let go since: what stays strong is a tone, not one knock after the other
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_HANDDRIVE_H_
