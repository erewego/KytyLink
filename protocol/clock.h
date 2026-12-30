#ifndef KYTYLINK_PROTOCOL_CLOCK_H_
#define KYTYLINK_PROTOCOL_CLOCK_H_

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

// The time comes from outside, in microseconds of a clock that does not go back.
namespace KytyLink {

// When something is due, if nothing is.
inline constexpr uint64_t NEVER = UINT64_MAX;

// A caller with several threads can read the clock in one and call from another a moment later. So a time may be a little
// earlier than the last one: it counts as no time passed. Every object that is given the time takes it through one of these.
class LatestTime {
public:
	uint64_t Note(uint64_t now_us) { return m_latest = std::max(m_latest, now_us); }
	// How long ago that was, 0 when it is still to come.
	static uint64_t Since(uint64_t then_us, uint64_t now_us) { return now_us > then_us ? now_us - then_us : 0; }

private:
	uint64_t m_latest = 0;
};

// What to say of when a datagram came (Opened::came_us). What waited for a thread that was late did not wait in the network, and that shall not make the pictures smaller. But once the system has had to throw
// away what came, because so much of it waited, fewer bytes do help: then for a while it does not count when things came but when they were received, and to the host that looks like the slow way that it is.
class Arrivals {
public:
	void                   RanOver(uint64_t now_us) { m_until = now_us + HOLD_US; }
	[[nodiscard]] uint64_t Of(uint64_t now_us, uint64_t came_us) const { return now_us < m_until ? 0 : came_us; }

private:
	static constexpr uint64_t HOLD_US = 1000000;

	uint64_t m_until = 0;
};

// How far apart pictures really are: the mean of the last ones, since titles do not draw evenly.
class Interval {
public:
	void Note(uint64_t now_us) { m_at[m_count++ % m_at.size()] = now_us; }
	// What was told, or less when they come faster. Slower ones change nothing here: under a ceiling a slow title's larger pictures are told a longer time (HostPictures::Rate), else sending them more slowly
	// gains nothing.
	[[nodiscard]] uint32_t Shorter(uint32_t told_us) const {
		if (m_count <= LEAST) {
			return told_us;
		}
		const size_t   over = std::min(m_count, m_at.size()) - 1;
		const uint64_t took = m_at[(m_count - 1) % m_at.size()] - m_at[(m_count - 1 - over) % m_at.size()];
		return static_cast<uint32_t>(std::min<uint64_t>(told_us, took / over));
	}

private:
	static constexpr size_t LEAST = 8;

	std::array<uint64_t, 17> m_at    = {};
	size_t                   m_count = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_CLOCK_H_
