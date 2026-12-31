#ifndef KYTYLINK_SESSION_REPEATS_H_
#define KYTYLINK_SESSION_REPEATS_H_

#include "protocol/clock.h"

#include <algorithm>
#include <cstdint>

namespace KytyLink {

// When a state is sent again that nothing newer has followed: soon at first, because the last one may be lost, and then often enough that
// the other end does not take it for gone.
class Repeats {
public:
	static constexpr uint64_t FIRST_US = 4000;
	static constexpr uint64_t MOST_US  = 100000;
	// So long without one, and the other end lets go of it.
	static constexpr uint64_t GONE_US  = 1000000;

	// A new one. `first_us`: a newer one is expected before that would be due.
	void Sent(uint64_t now_us, uint64_t first_us = FIRST_US) {
		m_wait_us = first_us;
		m_due     = now_us + m_wait_us;
	}
	void                   Again(uint64_t now_us) { // the same
		m_wait_us = std::min(m_wait_us * 2, MOST_US);
		m_due     = now_us + m_wait_us;
	}
	void                   Stop() { m_due = NEVER; }
	[[nodiscard]] uint64_t Due() const { return m_due; }

private:
	uint64_t m_wait_us = FIRST_US;
	uint64_t m_due     = NEVER;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_REPEATS_H_
