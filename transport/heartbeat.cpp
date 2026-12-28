#include "transport/heartbeat.h"

#include "protocol/control.h"

#include <algorithm>

namespace KytyLink {

int64_t Heartbeat::Least::Value() const {
	return *std::min_element(m_last.begin(), m_last.begin() + static_cast<ptrdiff_t>(std::clamp<size_t>(m_count, 1, m_last.size())));
}

size_t Heartbeat::Next(uint64_t now_us, std::span<uint8_t> out) {
	if (m_answer) {
		m_answer = false;
		return WritePing(ControlKind::Pong, m_answer_number, out, now_us);
	}
	if (now_us < m_ping_at) {
		return 0;
	}
	m_ping_at = now_us + PING_US;
	return WritePing(ControlKind::Ping, now_us, out);
}

bool Heartbeat::Receive(uint64_t now_us, std::span<const uint8_t> message) {
	uint64_t                number = 0;
	std::optional<uint64_t> clock;
	Heard(now_us);
	if (ReadPing(message, ControlKind::Ping, number)) {
		m_answer        = true;
		m_answer_number = number;
		m_ahead.Note(static_cast<int64_t>(now_us - number));
		return true;
	}
	if (ReadPing(message, ControlKind::Pong, number, &clock)) {
		if (number <= now_us) {
			m_trip.Note(static_cast<int64_t>(std::max<uint64_t>(now_us - number, 1)));
			if (clock) {
				m_best.Note(now_us, number, *clock);
			}
		}
		return true;
	}
	return false;
}

uint32_t Heartbeat::TripUs() const {
	return m_trip.Any() && m_ahead.Any() ? static_cast<uint32_t>(std::min<int64_t>(m_trip.Value(), INT32_MAX)) : 0;
}

} // namespace KytyLink
