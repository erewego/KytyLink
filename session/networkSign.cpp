#include "session/networkSign.h"

#include <algorithm>
#include <utility>

namespace KytyLink {

namespace {
constexpr uint64_t SECOND_US = 1000000;
constexpr uint32_t FROZEN_US = 100000; // a picture that stays for so long is seen by itself. Else one in 20 has to stay too long, as many as may have holes
} // namespace

void NetworkSign::Second(uint64_t now_us, bool bad) {
	std::shift_right(m_last.begin(), m_last.end(), 1);
	m_last[0] = {.end_us = now_us, .bad = bad};
	for (auto& from: m_waiting) {
		if (from != 0 && from + SECOND_US <= now_us) {
			Count(std::exchange(from, 0));
		}
	}
	Look();
}

void NetworkSign::Uneven(const Evenness::Second& second) {
	if (second.where != Evenness::Where::Way || (second.too_long * 20 <= second.shown && second.shown_gap_us < FROZEN_US)) {
		return;
	}
	if (second.from_us + SECOND_US <= m_last[0].end_us) {
		Count(second.from_us);
		Look();
	} else if (const auto free = std::ranges::find(m_waiting, 0u); free != m_waiting.end()) {
		*free = second.from_us;
	}
}

// The two count their seconds from different moments: so this one lies in two of the others. If one of them is bad already, that was this.
void NetworkSign::Count(uint64_t from_us) {
	One*     most   = nullptr;
	uint64_t shares = 0;
	for (auto& one: m_last) {
		const uint64_t end   = std::min(one.end_us, from_us + SECOND_US);
		const uint64_t begin = std::max(one.end_us - std::min(one.end_us, SECOND_US), from_us);
		if (end <= begin) {
			continue;
		}
		if (one.bad) {
			return;
		}
		if (end - begin > shares) {
			shares = end - begin;
			most   = &one;
		}
	}
	if (most != nullptr) {
		most->bad = true;
	}
}

void NetworkSign::Look() {
	const auto bad = static_cast<size_t>(std::ranges::count_if(m_last, &One::bad));
	m_is           = m_is ? bad != 0 : bad >= MOST;
}

} // namespace KytyLink
