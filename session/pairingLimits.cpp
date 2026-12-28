#include "session/pairingLimits.h"

#include <algorithm>

namespace KytyLink {

std::optional<PairingLimits::No> PairingLimits::MayAsk(const Address& from, uint64_t now_us) const {
	if (const uint64_t left = ShutFor(now_us); left != 0) {
		return No {NotNow::Shut, left};
	}
	uint64_t until = m_others_until;
	for (const auto& w: m_waits) {
		until = w.who.IsSameMachine(from) ? std::max(until, w.until) : until;
	}
	return until > now_us ? std::optional(No {NotNow::Later, until - now_us}) : std::nullopt;
}

PairingLimits::Waits& PairingLimits::PlaceOf(const Address& who) {
	auto place = std::find_if(m_waits.begin(), m_waits.end(), [&](const Waits& w) { return w.who.IsSameMachine(who); });
	if (place == m_waits.end()) {
		place  = std::min_element(m_waits.begin(), m_waits.end(), [](const Waits& a, const Waits& b) { return a.until < b.until; });
		*place = {.who = who};
	}
	return *place;
}

void PairingLimits::Shown(const Address& from, uint64_t now_us) {
	auto& place     = PlaceOf(from);
	place.not_tried = now_us < place.until + SHUT_US ? place.not_tried : 0; // else that was long ago
	place.until     = now_us + SAME_US;
	m_others_until  = now_us + OTHERS_US;
}

void PairingLimits::NotTried(const Address& from, uint64_t now_us) {
	auto& place    = PlaceOf(from);
	place.until    = now_us + std::min(SAME_US << std::min(place.not_tried++, 4u), SHUT_US);
	m_others_until = std::max(m_others_until, now_us + OTHERS_US);
}

void PairingLimits::TurnedAway(const Address& from, uint64_t now_us) {
	PlaceOf(from).until = now_us + SHUT_US;
	m_others_until      = std::max(m_others_until, now_us + OTHERS_US); // he may have another address
}

void PairingLimits::Tried(const Address& from) {
	PlaceOf(from)  = {.who = from};
	m_others_until = 0;
}

void PairingLimits::Wrong(const Address& from, uint64_t now_us) {
	Tried(from);
	m_wrong    = now_us < m_wrong_at + SHUT_US ? m_wrong + 1 : 1; // one a week is nobody who guesses
	m_shuts    = now_us < m_wrong_at + CALM_US ? m_shuts : 0;
	m_wrong_at = now_us;
	if (m_wrong >= MOST_WRONG) {
		m_wrong      = 0;
		m_shut_until = now_us + std::min(SAME_US << std::min(m_shuts++, 4u), SHUT_US);
	}
}

void PairingLimits::Right(const Address& from) {
	Tried(from);
	m_wrong = m_shuts = 0;
}

} // namespace KytyLink
