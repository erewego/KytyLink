#ifndef KYTYLINK_PROTOCOL_TIMES_H_
#define KYTYLINK_PROTOCOL_TIMES_H_

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace KytyLink {

// How long something took each time it happened in one second: in the middle, and at the worst.
struct Times {
	uint32_t middle_us = 0;
	uint32_t worst_us  = 0;

	bool operator==(const Times&) const = default;
};

// Gathers them. When there are more than it has room for, the middle is that of the last ones. One caller at a time; it asks for no memory.
class TimesTaken {
public:
	static constexpr size_t ROOM = 256;

	void Note(uint32_t us) {
		m_last[m_count++ % ROOM] = us;
		m_worst                  = std::max(m_worst, us);
	}
	// Since the last call. None: it did not happen.
	std::optional<Times> Take() {
		const size_t count = std::min(m_count, ROOM);
		if (count == 0) {
			return std::nullopt;
		}
		const auto middle = m_last.begin() + static_cast<ptrdiff_t>(count / 2);
		std::nth_element(m_last.begin(), middle, m_last.begin() + static_cast<ptrdiff_t>(count));
		const Times times {*middle, m_worst};
		m_count = 0;
		m_worst = 0;
		return times;
	}

private:
	std::array<uint32_t, ROOM> m_last  = {};
	size_t                     m_count = 0;
	uint32_t                   m_worst = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_TIMES_H_
