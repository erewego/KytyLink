#ifndef KYTYLINK_PROTOCOL_MEANTURNING_H_
#define KYTYLINK_PROTOCOL_MEANTURNING_H_

#include "protocol/pads.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace KytyLink {

// How fast a pad turned on average, of several samples of its sensor that become one: so whoever multiplies the one with the time from the one before it gets the angle that all of them made.
// Each sample counts for the time from the sample before it.
class MeanTurning {
public:
	static constexpr uint32_t BREAK_US = 100000; // so long without a sample, or a clock that was set: nothing is known of the time between the two

	void Takes(const PadState::Motion& sample) {
		const uint32_t since = sample.at_us - m_last.at_us; // (the clock wraps around)
		if (m_any && since == 0) { // the same sample, and more is known of it
			for (size_t i = 0; i < m_sum.size(); i++) {
				m_sum[i] += (static_cast<double>(sample.gyro[i]) - static_cast<double>(m_last.gyro[i])) * m_last_us;
			}
		} else {
			m_last_us = m_any && since <= BREAK_US ? since : 0;
			m_count++;
			m_us += m_last_us;
			for (size_t i = 0; i < m_sum.size(); i++) {
				m_sum[i] += static_cast<double>(sample.gyro[i]) * m_last_us;
			}
		}
		m_last = sample;
		m_any  = true;
	}
	// Of the samples since the last call of Next; of none, the last one.
	[[nodiscard]] std::array<float, 3> Mean() const {
		std::array<float, 3> mean = m_last.gyro;
		for (size_t i = 0; m_count > 1 && m_us != 0 && i < mean.size(); i++) {
			mean[i] = static_cast<float>(m_sum[i] / m_us);
		}
		return mean;
	}
	[[nodiscard]] bool Any() const { return m_count != 0; } // since then
	void               Next() {
		m_sum   = {};
		m_us    = 0;
		m_count = 0;
	}

private:
	PadState::Motion      m_last;
	bool                  m_any     = false;
	uint32_t              m_last_us = 0; // what m_last counts for
	std::array<double, 3> m_sum     = {};
	uint32_t              m_us      = 0;
	uint32_t              m_count   = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_MEANTURNING_H_
