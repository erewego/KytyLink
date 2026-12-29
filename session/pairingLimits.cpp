#include "session/pairingLimits.h"

#include <algorithm>

namespace KytyLink {

std::optional<PairingLimits::No> PairingLimits::MayAsk(const Address& from, uint64_t now_us) const {
	const auto own = std::find_if(m_devices.begin(), m_devices.end(), [&](const Device& d) { return d.who.IsSameMachine(from); });
	if (own != m_devices.end() && own->until > now_us && own->why == NotNow::Shut) {
		return No {NotNow::Shut, own->until - now_us};
	}
	const uint64_t until = std::max({m_others_until, IsSlow(now_us) ? m_shown_at + SLOW_US : 0, own != m_devices.end() ? own->until : 0});
	return until > now_us ? std::optional(No {NotNow::Later, until - now_us}) : std::nullopt;
}

PairingLimits::Device& PairingLimits::PlaceOf(const Address& who) {
	auto device = std::find_if(m_devices.begin(), m_devices.end(), [&](const Device& d) { return d.who.IsSameMachine(who); });
	if (device == m_devices.end()) {
		device  = std::min_element(m_devices.begin(), m_devices.end(), [](const Device& a, const Device& b) { return a.until < b.until; });
		*device = {.who = who};
	}
	return *device;
}

void PairingLimits::Shown(const Address& from, uint64_t now_us) {
	auto& device     = PlaceOf(from);
	device.not_tried = now_us < device.until + SHUT_US ? device.not_tried : 0; // else that was long ago
	device.until     = now_us + SAME_US;
	device.why       = NotNow::Later;
	m_others_until   = now_us + OTHERS_US;
	m_shown_at       = now_us;
}

void PairingLimits::NotTried(const Address& from, uint64_t now_us) {
	auto&          device = PlaceOf(from);
	const uint32_t before = std::min(device.not_tried++, 5u);
	device.until          = now_us + (before == 0 ? OTHERS_US : std::min(SAME_US << (before - 1), SHUT_US));
	m_others_until        = std::max(m_others_until, now_us + OTHERS_US);
}

void PairingLimits::TurnedAway(const Address& from, uint64_t now_us) {
	PlaceOf(from).until = now_us + SHUT_US;
	m_others_until      = std::max(m_others_until, now_us + OTHERS_US); // he may have another address
}

uint64_t PairingLimits::Wrong(const Address& from, uint64_t now_us) {
	auto&    device  = PlaceOf(from);
	uint64_t shut    = 0;
	device.wrong     = now_us < device.wrong_at + SHUT_US ? device.wrong + 1 : 1; // one a week is nobody who guesses
	device.shuts     = now_us < device.wrong_at + CALM_US ? device.shuts : 0;
	device.wrong_at  = now_us;
	device.not_tried = 0;
	if (device.wrong >= MOST_WRONG) {
		device.wrong = 0;
		device.why   = NotNow::Shut;
		shut         = std::min(SAME_US << std::min(device.shuts++, 4u), SHUT_US);
	}
	device.until   = now_us + shut;
	m_others_until = 0;
	m_wrong        = now_us < m_wrong_at + CALM_US ? std::min(m_wrong + 1, MANY_WRONG) : 1;
	m_wrong_at     = now_us;
	GoOnFrom(m_in_a_row + 1);
	return shut;
}

void PairingLimits::Right(const Address& from) {
	PlaceOf(from)  = {};
	m_others_until = 0;
	m_in_a_row     = 0;
}

} // namespace KytyLink
