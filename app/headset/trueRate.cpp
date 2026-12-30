#include "app/headset/trueRate.h"

#include <algorithm>
#include <cmath>

namespace KytyLink {

namespace {

constexpr uint64_t PAUSE_US = 250000;  // longer than any refresh: the runtime or the system had something else to do
constexpr float    SAME     = 0.02f;
constexpr float    SLOWEST  = 4;       // each fourth refresh

} // namespace

bool TrueRate::IsSame(uint32_t a, uint32_t b) {
	return std::abs(static_cast<float>(a) - static_cast<float>(b)) <= SAME * static_cast<float>(std::max(a, b));
}

void TrueRate::Let(uint64_t apart_us, uint64_t worked_us, uint32_t said) {
	if (said == 0) {
		return;
	}
	if (!IsSame(said, m_said)) {
		Begin();
		m_said = said;
	}
	// When we were not done within a refresh as it is said, it was not the display that kept us waiting.
	if (apart_us >= PAUSE_US || worked_us * said > 900000000) {
		return;
	}
	m_apart[m_count++] = static_cast<uint32_t>(apart_us);
	m_sum += apart_us;
	if (m_sum < ROUND_US && m_count < MOST) {
		return;
	}
	if (m_count >= LEAST) {
		const uint32_t now = Measured();
		if (IsSame(now, m_before)) {
			m_rate = IsSlower(now) ? now : m_said;
		}
		m_before = now;
	}
	m_count = 0;
	m_sum   = 0;
}

// Some pictures come a refresh or more late, and each comes a little early or late. So it is counted how many refreshes went by in all that time: by the
// shorter ones of the times between them, which are one refresh long.
uint32_t TrueRate::Measured() const {
	auto       apart = m_apart;
	const auto one   = apart.begin() + static_cast<std::ptrdiff_t>(m_count / 4);
	std::nth_element(apart.begin(), one, apart.begin() + static_cast<std::ptrdiff_t>(m_count));
	const uint64_t refresh   = std::max(*one, 1u);
	uint64_t       refreshes = 0;
	for (size_t i = 0; i < m_count; i++) {
		refreshes += std::max<uint64_t>((m_apart[i] + refresh / 2) / refresh, 1);
	}
	return static_cast<uint32_t>(refreshes * 1000000000 / std::max<uint64_t>(m_sum, 1));
}

// A half or a third of what it says is no other rate of the display: then it lets us through at each second or third refresh only, as some do with an app that
// was too slow.
bool TrueRate::IsSlower(uint32_t measured) const {
	const float times = static_cast<float>(m_said) / static_cast<float>(std::max(measured, 1u));
	const float whole = std::round(times);
	return times > 1 + SAME && !(whole >= 2 && whole <= SLOWEST && std::abs(times - whole) <= SAME * whole);
}

} // namespace KytyLink
