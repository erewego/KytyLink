#include "session/fullColour.h"

#include <algorithm>
#include <bit>

namespace KytyLink {

namespace {

constexpr uint64_t MINUTE_US   = 60000000;
constexpr uint64_t MOST_PAUSE  = 10 * MINUTE_US;
constexpr uint64_t HELD_US     = 10 * MINUTE_US; // so long it has to run for the pauses to begin anew
constexpr uint32_t TRIES       = 3;              // seconds, before it is given up for now: a connection's first one may be uneven
constexpr uint32_t PROVES      = 5;              // seconds with large pictures
constexpr uint32_t LAST        = 0b11111;        // these seconds are looked at,
constexpr int      MOST_BAD    = 3;              // and so many bad ones of them are too many;
constexpr uint32_t BAD_AT_ONCE = 0b11;           // before it is proven, these
constexpr uint32_t AS_ASKED    = 95;             // per cent

// Under five sixths of its bytes full colour has less than a quarter more than 4:2:0, and brightness begins to suffer (tests/full-colour.cpp).
bool IsBad(const FullColour::Second& s) {
	return s.share * 6 < 500 || s.left_out * 20 > s.pictures + s.left_out;
}

} // namespace

void FullColour::Begin() {
	*this = FullColour();
}

void FullColour::Asks(uint64_t kbit) {
	m_kbit = kbit;
	if ((m_state == State::Rests && kbit * 4 <= m_judged * 3) || (m_state == State::Runs && kbit * 10 > m_judged * 11)) {
		m_state   = State::Tries;
		m_seconds = 0;
	}
}

void FullColour::Rest(uint64_t now_us) {
	m_state    = State::Rests;
	m_too_slow = true;
	m_pause    = m_pause == 0 ? MINUTE_US : std::min(m_pause * 2, MOST_PAUSE);
	m_until    = now_us + m_pause;
	m_judged   = m_kbit;
}

void FullColour::Look(uint64_t now_us, const Second& s) {
	if (m_state == State::Rests && now_us >= m_until) {
		m_state   = State::Tries; // from the next second on: this one was not a try
		m_seconds = 0;
		return;
	}
	if (m_state == State::Rests || s.pictures + s.left_out == 0) {
		return;
	}
	if (m_state == State::Tries) {
		if (s.share < AS_ASKED || s.left_out != 0) { // 4:2:0 itself is too much, or still on its way up again: this is no try, and there is no hurry with the next one
			m_too_slow = m_too_slow || ++m_below >= TRIES;
			return;
		}
		m_below = 0;
		if (s.tried == 0) {
			return;
		}
		if (s.waited * 4 <= s.tried) { // (a few do on any network; on one that is too slow all do)
			m_state   = State::Runs;
			m_proven  = false;
			m_seconds = 0;
			m_bad     = 0;
			m_from    = now_us;
			m_judged  = m_kbit;
		} else if (++m_seconds >= TRIES) {
			Rest(now_us);
		}
		return;
	}
	const bool bad = IsBad(s);
	m_bad          = (m_bad << 1u | (bad ? 1u : 0u)) & LAST;
	m_seconds += !bad && s.large ? 1 : 0;
	m_proven   = m_proven || m_seconds >= PROVES;
	m_too_slow = m_too_slow && !m_proven;
	m_pause    = now_us >= m_from + HELD_US ? 0 : m_pause;
	if (m_proven ? std::popcount(m_bad) >= MOST_BAD : (m_bad & BAD_AT_ONCE) == BAD_AT_ONCE) {
		Rest(now_us);
	}
}

} // namespace KytyLink
