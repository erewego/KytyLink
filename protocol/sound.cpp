#include "protocol/sound.h"

#include "protocol/bytes.h"

#include <algorithm>
#include <cstring>

namespace KytyLink {

size_t SoundSender::Send(std::span<const uint8_t> piece, DatagramEnd& end, std::span<uint8_t> datagram, uint8_t surround) {
	if (!Fits(piece)) {
		return 0;
	}
	if (surround != m_before_surround) { // a datagram has one kind only
		m_before_bytes = 0;
	}
	ByteWriter w(DatagramEnd::BodyOf(datagram));
	w.U32(m_number + 1);
	w.U16(static_cast<uint16_t>(piece.size()));
	w.U16(static_cast<uint16_t>(m_before_bytes));
	if (surround != 0) {
		w.U8(surround);
	}
	w.Bytes(piece);
	w.Bytes(std::span<const uint8_t>(m_before).first(m_before_bytes));
	if (!w.Ok()) {
		return 0;
	}
	Count(piece, surround);
	return end.Seal(Channel::Sound, static_cast<uint8_t>(surround != 0 ? SoundKind::Surround : SoundKind::Piece), datagram, w.Written());
}

void SoundSender::LeftOut(std::span<const uint8_t> piece, uint8_t surround) {
	if (Fits(piece)) {
		Count(piece, surround);
	}
}

void SoundSender::Count(std::span<const uint8_t> piece, uint8_t surround) {
	m_number++;
	m_before_surround = surround;
	std::memcpy(m_before.data(), piece.data(), piece.size());
	m_before_bytes = piece.size();
}

void SoundReceiver::Receive(uint64_t now_us, const Opened& message) {
	now_us = m_time.Note(now_us);
	const bool several = message.header.kind == static_cast<uint8_t>(SoundKind::Surround);
	if (message.header.channel != Channel::Sound || (!several && message.header.kind != static_cast<uint8_t>(SoundKind::Piece))) {
		return;
	}
	ByteReader     r(message.body);
	const uint32_t number      = r.U32();
	const size_t   size        = r.U16();
	const size_t   size_before = r.U16();
	const uint8_t  surround    = several ? r.U8() : uint8_t {0};
	const auto     piece       = r.Bytes(size);
	const auto     before      = r.Bytes(size_before);
	// No sender uses the last number, and after it `m_next` would begin at 0 again.
	if (!r.Ok() || r.Left() != 0 || number == 0 || number == UINT32_MAX || size == 0 || size > MAX_SOUND_BYTES || size_before > MAX_SOUND_BYTES ||
	    (number == 1 && size_before != 0) || (several && (!IsSurround(surround) || size % (size_t {surround} * 2) != 0 || size_before % (size_t {surround} * 2) != 0))) {
		m_counts.refused++;
		return;
	}
	const auto sender = m_sender.Note(message.header.sequence, number);
	if (sender == SenderWatch::Is::OneBefore) {
		return;
	}
	if (m_next == 0 || sender == SenderWatch::Is::Another || (number > m_next && number - m_next > MOST_MISSING)) {
		for (auto& slot: m_slots) {
			slot.number = 0;
		}
		m_next   = size_before != 0 ? number - 1 : number;
		m_newest = 0;
		m_gap    = 0;
	}
	if (size_before != 0) {
		Keep(now_us, number - 1, before, true, surround);
	}
	Keep(now_us, number, piece, false, surround);
}

void SoundReceiver::Keep(uint64_t now_us, uint32_t number, std::span<const uint8_t> bytes, bool mended, uint8_t surround) {
	if (number < m_next) {
		return; // played, or given up
	}
	if (const uint32_t most = surround != 0 ? SURROUND_PIECES : PIECES; number - m_next >= most) {
		// Too far ahead: the oldest go.
		const uint32_t next = number - most + 1;
		m_gap = std::min(m_gap + (next - m_next), MOST_MISSING);
		m_counts.missing += next - m_next;
		m_next = next;
	}
	auto& slot = m_slots[number % m_slots.size()];
	if (slot.number == number) {
		return;
	}
	slot.number   = number;
	slot.size     = static_cast<uint16_t>(bytes.size());
	slot.mended   = mended;
	slot.surround = surround;
	slot.at       = now_us;
	std::memcpy(slot.bytes.data(), bytes.data(), bytes.size());
	m_newest = std::max(m_newest, number);
}

bool SoundReceiver::Take(uint64_t now_us, SoundPiece& piece) {
	now_us = m_time.Note(now_us);
	if (m_next == 0) {
		return false;
	}
	// A later piece that has been here long enough ends the waiting for those before it. m_newest is less than m_slots.size() ahead.
	for (uint32_t n = m_next; n <= m_newest; n++) {
		auto& slot = m_slots[n % m_slots.size()];
		if (slot.number != n) {
			continue;
		}
		if (n != m_next && now_us - slot.at < m_patience_us) {
			return false;
		}
		m_counts.pieces++;
		m_counts.mended += slot.mended ? 1 : 0;
		m_counts.missing += n - m_next;
		piece  = {n, std::min(m_gap + (n - m_next), MOST_MISSING), std::span<const uint8_t>(slot.bytes).first(slot.size), slot.at, slot.surround};
		m_gap  = 0;
		m_next = n + 1;
		return true;
	}
	return false;
}

uint32_t SoundReceiver::Waiting() const {
	uint32_t count = 0;
	for (const auto& slot: m_slots) {
		count += m_next != 0 && slot.number >= m_next ? 1 : 0;
	}
	return count;
}

} // namespace KytyLink
