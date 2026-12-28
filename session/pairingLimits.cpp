#include "session/pairingLimits.h"

#include <algorithm>

namespace KytyLink {

std::optional<PairingLimits::No> PairingLimits::Ask(const Address& from, bool busy, uint64_t now_us) {
	if (const auto* own = Find(from); own != nullptr && own->until > now_us) {
		return No {own->why, own->until - now_us};
	}
	const uint64_t open = std::max(m_others_until, IsSlow(now_us) ? m_shown_at + SLOW_US : 0);
	Place*         mine = nullptr;
	Place*         room = nullptr;
	for (auto& place: m_line) {
		if (place.until <= now_us) {
			room = &place;
		} else if (place.who.IsSameMachine(from)) {
			mine = &place;
		}
	}
	if (mine == nullptr && room != nullptr) {
		mine  = room;
		*mine = {.who = from, .number = ++m_came};
	}
	const bool first = mine != nullptr && std::none_of(m_line.begin(), m_line.end(), [&](const Place& p) { return p.until > now_us && p.number < mine->number; });
	if (first && !busy && open <= now_us) {
		*mine = {};
		return std::nullopt;
	}
	const uint64_t left = first && !busy ? open - now_us : LINE_US;
	if (mine != nullptr) {
		mine->until = now_us + left + LATE_US;
	}
	return No {NotNow::Later, left};
}

PairingLimits::Device* PairingLimits::Find(const Address& who) {
	const auto device = std::find_if(m_devices.begin(), m_devices.end(), [&](const Device& d) { return d.who.IsSameMachine(who); });
	return device != m_devices.end() ? &*device : nullptr;
}

PairingLimits::Device& PairingLimits::PlaceOf(const Address& who) {
	auto* device = Find(who);
	if (device == nullptr) {
		device  = &*std::min_element(m_devices.begin(), m_devices.end(), [](const Device& a, const Device& b) { return a.until < b.until; });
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
	auto& device   = PlaceOf(from);
	device.until   = now_us + std::min(SAME_US << std::min(device.not_tried++, 4u), SHUT_US);
	m_others_until = std::max(m_others_until, now_us + OTHERS_US);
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
	return shut;
}

void PairingLimits::Right(const Address& from) {
	if (auto* device = Find(from); device != nullptr) {
		*device = {};
	}
	m_others_until = 0;
}

} // namespace KytyLink
