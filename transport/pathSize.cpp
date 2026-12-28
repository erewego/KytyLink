#include "transport/pathSize.h"

#include "protocol/bytes.h"

#include <algorithm>

namespace KytyLink {

namespace {

constexpr uint64_t ANSWER_US     = 200000;   // no home network takes so long
constexpr uint32_t MOST_TIMES    = 3;        // so far apart, one of them gets through a bad moment
constexpr uint64_t CONFIRM_US    = 500000;   // so often the found size is tried again
constexpr uint64_t LOOK_AGAIN_US = 60000000; // the way may have become wider, or it was only a bad moment
constexpr size_t   CLOSE_ENOUGH  = 8;

} // namespace

bool PathSize::Receive(uint64_t now_us, const Opened& message) {
	m_heard_at = now_us;
	if (message.header.channel != Channel::Control) {
		return false;
	}
	ByteReader     r(message.body);
	const uint32_t number = r.U32();
	if (!r.Ok()) {
		return true;
	}
	if (message.header.kind == static_cast<uint8_t>(Kind::Try)) {
		if (number != NO_SIZE || !m_answer) { // one with a size came with it: that answer says more
			m_answer_number = number;
		}
		m_answer = true;
	} else if (message.header.kind == static_cast<uint8_t>(Kind::Here) && m_trying != 0 && number == m_number) {
		const bool larger = m_trying > m_good;
		m_good            = m_trying;
		m_trying          = 0;
		m_due             = larger ? now_us : now_us + CONFIRM_US;
	}
	return true;
}

void PathSize::NotThrough(uint64_t now_us, size_t bytes) {
	m_trying = 0;
	m_due    = now_us;
	if (bytes <= LEAST) { // there is nothing smaller to try
		m_due += CONFIRM_US;
		return;
	}
	m_bad        = std::min(m_bad, bytes);
	m_look_again = now_us + LOOK_AGAIN_US;
	if (m_good >= m_bad) {
		m_good = LEAST;
	}
}

void PathSize::TooLarge(uint64_t now_us, size_t bytes) {
	if (bytes < m_bad) {
		NotThrough(now_us, bytes);
	}
}

void PathSize::Choose(uint64_t now_us) {
	if (now_us >= m_look_again) {
		m_look_again = NEVER;
		m_bad        = MAX_DATAGRAM + 1;
	}
	if (m_bad > MAX_DATAGRAM) {
		m_trying = MAX_DATAGRAM; // mostly it is this, and then it was one round trip
	} else {
		m_trying = m_bad - m_good > CLOSE_ENOUGH ? m_good + (m_bad - m_good) / 2 : m_good;
	}
	m_times = 0;
	m_number++;
}

size_t PathSize::Next(uint64_t now_us, DatagramEnd& end, std::span<uint8_t> datagram) {
	const auto seal = [&](Kind kind, uint32_t number, size_t size) -> size_t {
		const auto body = DatagramEnd::BodyOf(datagram);
		size -= std::min(size, HEADER_BYTES + TAG_BYTES);
		if (body.size() < size) {
			return 0;
		}
		std::fill_n(body.begin(), size, uint8_t {0});
		ByteWriter(body).U32(number);
		return end.Seal(Channel::Control, static_cast<uint8_t>(kind), datagram, size);
	};
	if (m_answer) {
		m_answer = false;
		return seal(Kind::Here, m_answer_number, HEADER_BYTES + 4 + TAG_BYTES);
	}
	if (m_ask) {
		m_ask = false;
		return seal(Kind::Try, NO_SIZE, LEAST);
	}
	if (now_us < m_due) {
		return 0;
	}
	// When nothing at all came since, the way is dead for the moment and not narrow.
	if (m_trying != 0 && m_heard_at > m_tried_at && ++m_times == MOST_TIMES) {
		NotThrough(now_us, m_trying);
	}
	const bool again = m_trying > LEAST;
	if (m_trying == 0) {
		if (now_us < m_due) {
			return 0;
		}
		Choose(now_us);
	}
	m_ask      = again;
	m_tried_at = now_us;
	m_due      = now_us + ANSWER_US;
	return seal(Kind::Try, m_number, m_trying);
}

} // namespace KytyLink
