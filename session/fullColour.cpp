#include "session/fullColour.h"

#include <algorithm>
#include <bit>

namespace KytyLink {

namespace {

constexpr uint64_t MINUTE_US  = 60000000;
constexpr uint64_t MOST_PAUSE = 10 * MINUTE_US;
constexpr uint64_t HELD_US    = 10 * MINUTE_US; // so long it has to run for the pauses to begin anew
constexpr uint32_t CLEAR      = 4;               // tries in a row in which nearly all waited, and it is given up for now
constexpr uint32_t LATELY     = 7;               // of so many seconds while it runs
constexpr uint32_t MOST_BAD   = 5;               // were so many too slow, it is given up. Not fewer: 3 s of a slow network can lie in four of these seconds
constexpr uint32_t BELOW      = 3;               // in which 4:2:0 had too little for itself, and the network is called slow
constexpr uint32_t IS_WELL    = 5;               // seconds that it runs well, and the network is not called slow any more
constexpr uint32_t AS_ASKED   = 95;              // per cent

// Under five sixths of its bytes full colour has less than a quarter more than 4:2:0, and brightness begins to suffer (tests/full-colour.cpp).
bool IsBad(const FullColour::Second& s) {
	return s.share * 6 < 500 || s.left_out * 20 > s.pictures + s.left_out;
}

// Nine in ten. (On a machine with twice as many threads as it can run it was one in nine.)
bool NearlyAllWaited(const FullColour::Second& s) {
	return s.tried != 0 && s.waited * 10 >= s.tried * 9;
}

bool MostWaited(const FullColour::Second& s) {
	return s.tried != 0 && s.waited * 2 >= s.tried;
}

bool HasAll(const FullColour::Second& s) {
	return s.share >= AS_ASKED && s.left_out == 0;
}

} // namespace

void FullColour::Begin() {
	*this = FullColour();
}

void FullColour::Asks(uint64_t kbit) {
	m_kbit = kbit;
	if ((m_state == State::Rests && kbit * 4 <= m_judged * 3) || (m_state == State::Runs && kbit * 10 > m_judged * 11)) {
		m_state = State::Tries;
		m_bad   = 0;
	}
}

void FullColour::Rest(uint64_t now_us) {
	m_state    = State::Rests;
	m_too_slow = true;
	m_pause    = m_pause == 0 ? MINUTE_US : std::min(m_pause * 2, MOST_PAUSE);
	m_until    = now_us + m_pause;
	m_judged   = m_kbit;
	m_bad      = 0;
}

void FullColour::Look(uint64_t now_us, const Second& s) {
	if (m_state == State::Rests && now_us >= m_until) {
		m_state = State::Tries; // from the next second on: this one was not a try
		m_bad   = 0;
		return;
	}
	if (m_state == State::Rests || s.pictures + s.left_out == 0) {
		return;
	}
	if (m_state == State::Tries) {
		if (!HasAll(s)) { // 4:2:0 itself is too much, or still on its way up again: this is no try, and there is no hurry with the next one
			m_too_slow = m_too_slow || ++m_below >= BELOW;
			return;
		}
		m_below = 0;
		if (s.tried == 0) {
			return;
		}
		if (s.waited * 2 <= s.tried) {
			m_state  = State::Runs;
			m_lately = 0;
			m_good   = 0;
			m_from   = now_us;
			m_judged = m_kbit;
			return;
		}
		m_bad = NearlyAllWaited(s) ? m_bad + 1 : 0;
		if (m_bad >= CLEAR) {
			Rest(now_us);
		}
		return;
	}
	const bool bad = IsBad(s);
	m_lately       = HasAll(s) ? 0 : (m_lately << 1 | (bad && MostWaited(s) ? 1 : 0)) & ((1u << LATELY) - 1);
	m_good         = bad ? 0 : m_good + 1;
	m_too_slow     = m_too_slow && m_good < IS_WELL;
	m_pause        = now_us >= m_from + HELD_US ? 0 : m_pause;
	if (std::popcount(m_lately) >= static_cast<int>(MOST_BAD)) {
		Rest(now_us);
	}
}

} // namespace KytyLink
