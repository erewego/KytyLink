#ifndef KYTYLINK_PROTOCOL_UNREAD_H_
#define KYTYLINK_PROTOCOL_UNREAD_H_

#include "protocol/times.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace KytyLink {

// What the player did on one pad and the title has not read yet, for how long that takes. Plain numbers, no memory; the oldest go when there are too many.
// One caller at a time.
class UnreadInput {
public:
	static constexpr int32_t MOST_US = 1000000; // a title that reads no pad for longer is loading, or a clock is wrong: that is not how long presses take

	// The app heard of it then, by its clock.
	void Add(uint32_t heard_us) { m_heard[m_next++ % m_heard.size()] = heard_us; }
	// The title has read all up to that one, at `now_us` of our clock, which is `apart_us` before the app's.
	void Read(uint64_t now_us, int64_t apart_us, uint32_t up_to_us, TimesTaken& took) {
		const auto theirs = static_cast<uint32_t>(now_us - static_cast<uint64_t>(apart_us));
		m_first           = std::max(m_first, m_next - std::min(m_next, static_cast<uint32_t>(m_heard.size())));
		for (; m_first != m_next && static_cast<int32_t>(up_to_us - m_heard[m_first % m_heard.size()]) >= 0; m_first++) {
			const auto us = static_cast<int32_t>(theirs - m_heard[m_first % m_heard.size()]);
			if (us > -MOST_US && us < MOST_US) {
				took.Note(static_cast<uint32_t>(std::max(us, 0))); // (the clocks are known to within half of the way there and back)
			}
		}
	}

private:
	std::array<uint32_t, 32> m_heard = {};
	uint32_t                 m_first = 0;
	uint32_t                 m_next  = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_UNREAD_H_
