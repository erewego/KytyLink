#include "session/line.h"

#include <algorithm>
#include <utility>

namespace KytyLink {

Close Closing(CloseReason reason, const char* text) {
	Close close {.reason = reason};
	SetText(close.text, text);
	return close;
}

bool Line::Begin(TcpSocket connection, const Introduction& by, uint64_t until_us, Error& error) {
	const bool ok = by.own.Is() ? m_way.Begin(std::move(connection), by.own, by.host, CiphersHere(), until_us, error)
	                            : m_way.Begin(std::move(connection), by.secret, CiphersHere(), until_us, error);
	if (!ok) {
		return false;
	}
	Begin();
	return true;
}

void Line::Begin() {
	const std::lock_guard lock(m_mutex);
	m_beat = Heartbeat(NowUs());
}

Line::Got Line::Hear(uint64_t until_us, std::span<const uint8_t>& message) {
	message = {};
	std::array<uint8_t, 64> out;
	while (!m_closed && !m_lost) {
		size_t beat = 0;
		do {
			{
				const std::lock_guard lock(m_mutex);
				beat = m_beat.Next(NowUs(), out);
			}
			if (beat != 0) {
				Say(std::span<const uint8_t>(out).first(beat));
			}
		} while (beat != 0);

		ControlHead head;
		const auto  got = m_way.Receive(until_us, message, m_why);
		if (got == ControlWay::Got::Nothing) {
			const std::lock_guard lock(m_mutex);
			if (!m_beat.Gone(NowUs())) {
				return Got::Nothing;
			}
			m_why.Set("the other end is gone: nothing has been heard of it");
			m_lost = true;
		} else if (got == ControlWay::Got::Ended) {
			m_closed = true;
		} else if (got == ControlWay::Got::Broken) {
			m_lost = true;
		} else if (!ReadControlHead(message, head)) {
			m_why.Set("the other end says what is not KytyLink's");
			m_lost = true;
		} else if (ReadClose(message, m_word)) {
			m_closed = true;
		} else {
			const std::lock_guard lock(m_mutex);
			if (!m_beat.Receive(NowUs(), message)) {
				return Got::Message;
			}
			if (NowUs() >= until_us) {
				message = {};
				return Got::Nothing;
			}
		}
	}
	message = {};
	return m_closed ? Got::Closed : Got::Lost;
}

bool Line::Say(std::span<const uint8_t> message) {
	Error error;
	if (m_closed || m_lost || message.empty() || !m_way.Send(message, error)) {
		m_why = error.Any() ? error : m_why; // Receive will find that it is over, but not why
		return false;
	}
	return true;
}

void Line::Finish(const Close& word) {
	std::array<uint8_t, 256> out;
	if (!m_closed) {
		Say(std::span<const uint8_t>(out).first(WriteClose(word, out)));
	}
	if (!m_lost) {
		m_way.End(NowUs() + GOODBYE_US);
	}
	m_lost = true;
}

void Line::Heard(uint64_t now_us) {
	const std::lock_guard lock(m_mutex);
	m_beat.Heard(now_us);
}

uint32_t Line::TripUs() const {
	const std::lock_guard lock(m_mutex);
	return m_beat.TripUs();
}

uint64_t Line::TheirClock(uint64_t our_us) const {
	const std::lock_guard lock(m_mutex);
	return m_beat.TheirClock(our_us);
}

std::optional<int64_t> Line::BestTrip() const {
	const std::lock_guard lock(m_mutex);
	return m_beat.BestTrip();
}

} // namespace KytyLink
