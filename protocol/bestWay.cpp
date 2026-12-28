#include "protocol/bestWay.h"

#include <algorithm>

namespace KytyLink {

namespace {

constexpr double  MOST_APART = 0.001; // twice as fast as a system sets its clock right
constexpr int64_t MOST_TRIP  = int64_t {1} << 60u; // leaves room to add to it

// The other clock may say anything, so that these may wrap around.
int64_t Less(uint64_t a, uint64_t b) {
	return static_cast<int64_t>(a - b);
}

int64_t Less(int64_t a, int64_t b) {
	return Less(static_cast<uint64_t>(a), static_cast<uint64_t>(b));
}

int64_t Sum(int64_t a, int64_t b) {
	return static_cast<int64_t>(static_cast<uint64_t>(a) + static_cast<uint64_t>(b));
}

} // namespace

int64_t BestWay::Possible(const Exchange& e, int64_t trip) const {
	return Sum(e.trip, std::clamp<int64_t>(Less(trip, e.trip), m_best_round - e.round, 0));
}

int64_t BestWay::Clocks(const Exchange& from, const Exchange& to) const {
	const int64_t trip  = std::clamp(Less(to.trip, from.trip), -MOST_TRIP, MOST_TRIP);
	const int64_t round = to.round - from.round;
	// The way here changed by something between nothing and `round`, and what is left of `trip` the clocks have done: as near to what they did before
	// as that allows.
	return std::clamp(static_cast<int64_t>(m_apart * static_cast<double>(to.at - from.at)), trip - std::max<int64_t>(round, 0) - UNREST_US,
	                  trip - std::min<int64_t>(round, 0) + UNREST_US);
}

void BestWay::EndWindow() {
	const int64_t  round = m_lately.round - m_from.round;
	const uint64_t past  = m_lately.at - m_from.at;
	const bool     same  = round >= -3 * UNREST_US && round <= 3 * UNREST_US;
	m_trip = Possible(m_lately, same ? Sum(m_from_trip, Clocks(m_from, m_lately)) : Sum(m_trip, Clocks(m_before, m_lately)));
	if (same && past >= LEARN_US) {
		m_apart = std::clamp(static_cast<double>(Less(m_trip, m_from_trip)) / static_cast<double>(past), -MOST_APART, MOST_APART);
	}
	m_before = m_lately;
	if (!same || past >= LONG_US) {
		m_from      = m_lately;
		m_from_trip = m_trip;
	}
}

void BestWay::Note(uint64_t now_us, uint64_t asked_us, uint64_t answered_us) {
	const Exchange e {.at = now_us, .trip = Less(now_us, answered_us), .round = Less(now_us, asked_us)};
	if (e.round < 0 || e.round > MOST_US) {
		return;
	}
	if (m_any && now_us - m_since < WINDOW_US) {
		m_lately = e.round <= m_lately.round ? e : m_lately;
	} else {
		if (m_any) {
			EndWindow();
		}
		m_since  = now_us;
		m_lately = e;
	}
	if (!m_any || e.round < m_best_round) {
		if (!m_any || e.round < m_from.round - 3 * UNREST_US) {
			m_from      = e;
			m_from_trip = e.trip;
		}
		m_any        = true;
		m_best_round = e.round;
		m_before     = e;
		m_trip       = e.trip;
	}
}

} // namespace KytyLink
