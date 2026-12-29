#include "app/headset/eyeSize.h"

#include <algorithm>

namespace KytyLink {

namespace {

// Of a refresh, in eighths. The rest is the runtime's, which puts the images onto the display with the same card, and for what comes in between.
constexpr uint64_t TOO_MUCH = 6;
constexpr uint64_t WELL     = 5;

// What three of four pictures keep to: a single slow one says nothing.
template <size_t N>
uint32_t MostOf(std::array<uint32_t, N>& all) {
	const auto at = all.begin() + N * 3 / 4;
	std::nth_element(all.begin(), at, all.end());
	return *at;
}

} // namespace

void EyeSize::Begin(uint32_t most) {
	*this  = {};
	m_most = std::max(most, OWN);
}

bool EyeSize::Took(uint32_t unpack_us, uint32_t draw_us, uint32_t refresh_us, uint64_t now_us) {
	if (m_most == OWN || draw_us == 0 || refresh_us == 0) { // (0: this card does not tell)
		return false;
	}
	if (refresh_us > m_refresh + m_refresh / 20 || refresh_us + refresh_us / 20 < m_refresh) {
		m_count = 0;
		m_rests = 0;
		m_rest  = FIRST_REST;
	}
	m_refresh         = refresh_us;
	m_unpack[m_count] = unpack_us;
	m_draw[m_count]   = draw_us;
	if (++m_count < ROUND) {
		return false;
	}
	m_count             = 0;
	m_unpack_us         = MostOf(m_unpack);
	m_draw_us           = MostOf(m_draw);
	const uint64_t all  = uint64_t {m_unpack_us} + m_draw_us;
	const bool     much = all * 8 > TOO_MUCH * refresh_us;
	if (!much && (m_now == m_most || now_us < m_rests)) {
		return false;
	}
	// The largest one that goes well, if it takes as much longer as it has more pixels.
	uint32_t best = much ? m_now - (m_now > OWN ? 1 : 0) : m_most;
	while (best > OWN && (uint64_t {m_unpack_us} + uint64_t {m_draw_us} * best * best / (m_now * m_now)) * 8 > WELL * refresh_us) {
		best--;
	}
	if (much ? best >= m_now : best <= m_now) {
		return false;
	}
	if (much) {
		m_rests = now_us + m_rest;
		m_rest  = std::min(m_rest * 2, LONGEST_REST);
	}
	m_now = best;
	return true;
}

} // namespace KytyLink
