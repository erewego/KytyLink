#ifndef KYTYLINK_APP_HEADSET_TRUERATE_H_
#define KYTYLINK_APP_HEADSET_TRUERATE_H_

#include <array>
#include <cstddef>
#include <cstdint>

namespace KytyLink {

// How often the headset really shows a picture: by when its runtime lets each one begin, and not by what it says. One was seen that had put its display at 72 Hz
// and went on to say 120. Sums alone: no clock and no OpenXR. All rates are pictures in 1000 s.
class TrueRate {
public:
	void Begin() { *this = {}; }
	// With each picture that somebody sees: so long after the one before it was let through, and of that so long we worked before we asked for it. `said`: the
	// runtime's word; with another one all begins anew.
	void Let(uint64_t apart_us, uint64_t worked_us, uint32_t said);
	// 0: not known yet, which takes about a second. As it was said, unless it is slower.
	[[nodiscard]] uint32_t Rate() const { return m_rate; }

	static bool IsSame(uint32_t a, uint32_t b); // but for what a clock makes of it

private:
	[[nodiscard]] uint32_t Measured() const;
	[[nodiscard]] bool     IsSlower(uint32_t measured) const;

	static constexpr uint64_t ROUND_US = 500000; // two rounds in a row have to say the same
	static constexpr size_t   MOST     = 256;
	static constexpr size_t   LEAST    = 12;     // pictures of a round that is worth something

	std::array<uint32_t, MOST> m_apart  = {};
	size_t                     m_count  = 0;
	uint64_t                   m_sum    = 0;
	uint32_t                   m_said   = 0;
	uint32_t                   m_before = 0; // what the last round has said
	uint32_t                   m_rate   = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_TRUERATE_H_
