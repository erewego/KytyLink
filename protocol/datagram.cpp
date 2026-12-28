#include "protocol/datagram.h"

#include "protocol/bytes.h"

#include <algorithm>

namespace KytyLink {

std::span<uint8_t> DatagramEnd::BodyOf(std::span<uint8_t> datagram) {
	if (datagram.size() < HEADER_BYTES + TAG_BYTES) {
		return {};
	}
	return datagram.subspan(HEADER_BYTES, std::min(datagram.size(), MAX_DATAGRAM) - HEADER_BYTES - TAG_BYTES);
}

size_t DatagramEnd::Seal(Channel channel, uint8_t kind, std::span<uint8_t> datagram, size_t body_bytes) {
	if (body_bytes > BodyOf(datagram).size() || datagram.size() < HEADER_BYTES + TAG_BYTES) {
		return 0;
	}
	// Used up also when sealing fails. 64 bits do not run out.
	const Header header {m_session, m_side, channel, kind, m_next.fetch_add(1, std::memory_order_relaxed)};
	const auto head = datagram.first<HEADER_BYTES>();
	ByteWriter w(head);
	w.U32(header.session);
	w.U8(static_cast<uint8_t>(header.from));
	w.U8(static_cast<uint8_t>(header.channel));
	w.U8(header.kind);
	w.U8(0);
	w.U64(header.sequence);
	if (!m_cipher.Seal(header, head, datagram.subspan(HEADER_BYTES, body_bytes), datagram.subspan(HEADER_BYTES + body_bytes).first<TAG_BYTES>())) {
		return 0;
	}
	return HEADER_BYTES + body_bytes + TAG_BYTES;
}

bool DatagramEnd::Open(std::span<uint8_t> datagram, Opened& out) {
	if (datagram.size() < HEADER_BYTES + TAG_BYTES || datagram.size() > MAX_DATAGRAM) {
		return false;
	}
	const auto head = datagram.first<HEADER_BYTES>();
	ByteReader r(head);
	Header     header;
	header.session     = r.U32();
	const uint8_t from = r.U8();
	header.channel     = static_cast<Channel>(r.U8()); // one that this build does not know is the caller's to skip
	header.kind        = r.U8();
	r.U8();
	header.sequence = r.U64();
	header.from     = m_side == Side::Host ? Side::App : Side::Host;
	// Our own datagrams sent back to us are refused with the rest.
	if (header.session != m_session || from != static_cast<uint8_t>(header.from) || header.sequence == 0 || WasHere(header.sequence)) {
		return false;
	}
	const auto body = datagram.subspan(HEADER_BYTES, datagram.size() - HEADER_BYTES - TAG_BYTES);
	if (!m_cipher.Open(header, head, body, datagram.last<TAG_BYTES>())) {
		return false;
	}
	NoteHere(header.sequence); // only now: before, anyone could have written it
	out = {header, body};
	return true;
}

bool DatagramEnd::WasHere(uint64_t sequence) const {
	if (sequence > m_newest) {
		return false;
	}
	return m_newest / 64 - sequence / 64 >= m_here.size() || (m_here[sequence / 64 % m_here.size()] >> (sequence % 64) & 1u) != 0;
}

void DatagramEnd::NoteHere(uint64_t sequence) {
	if (sequence > m_newest) {
		const uint64_t words = std::min<uint64_t>(sequence / 64 - m_newest / 64, m_here.size());
		for (uint64_t i = 0; i < words; i++) {
			m_here[(sequence / 64 - i) % m_here.size()] = 0;
		}
		m_newest = sequence;
	}
	m_here[sequence / 64 % m_here.size()] |= uint64_t {1} << (sequence % 64);
}

SenderWatch::Is SenderWatch::Note(uint64_t sequence, uint32_t number) {
	if (sequence < m_from) {
		return Is::OneBefore;
	}
	if (sequence <= m_sequence) {
		return Is::Same;
	}
	const bool fell = number < m_number;
	m_sequence      = sequence;
	m_number        = number;
	m_from          = fell ? sequence : m_from;
	return fell ? Is::Another : Is::Same;
}

} // namespace KytyLink
