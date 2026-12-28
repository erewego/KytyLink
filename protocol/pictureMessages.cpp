#include "protocol/pictureMessages.h"

#include "protocol/bytes.h"

#include <algorithm>

namespace KytyLink {

namespace {
constexpr uint8_t  REPORT_BYTES    = 33;
constexpr uint32_t FACTS_SIZE_BITS = 20;
static_assert(MAX_FACTS_BYTES < 1u << FACTS_SIZE_BITS && PIECE_BYTES < 1u << (32 - FACTS_SIZE_BITS));
}

size_t WritePieceHead(const PieceHead& head, std::span<uint8_t> body) {
	ByteWriter w(body);
	w.U32(head.picture);
	w.U16(head.piece);
	w.U16(head.packets);
	w.U16(head.coarse);
	w.U16(head.sent_so_far);
	w.U32(head.facts_bytes | static_cast<uint32_t>(head.facts_piece) << FACTS_SIZE_BITS);
	w.U32(head.started_us);
	w.U32(head.sent_us);
	w.U32(head.echo_us);
	return w.Ok() ? w.Written() : 0;
}

bool ReadPieceHead(std::span<const uint8_t> body, PieceHead& head, std::span<const uint8_t>& data) {
	ByteReader r(body);
	head.picture     = r.U32();
	head.piece       = r.U16();
	head.packets     = r.U16();
	head.coarse      = r.U16();
	head.sent_so_far = r.U16();
	const uint32_t facts = r.U32();
	head.facts_bytes = facts & ((1u << FACTS_SIZE_BITS) - 1);
	head.facts_piece = static_cast<uint16_t>(facts >> FACTS_SIZE_BITS);
	head.started_us  = r.U32();
	head.sent_us     = r.U32();
	head.echo_us     = r.U32();
	data             = r.Rest();
	if (!r.Ok() || head.picture == 0 || head.packets > MAX_PACKETS || head.coarse > head.packets || head.facts_bytes > MAX_FACTS_BYTES ||
	    head.facts_piece < LEAST_FACTS_PIECE || head.facts_piece > PIECE_BYTES) {
		return false;
	}
	const uint32_t facts_pieces = FactsPieces(head.facts_bytes, head.facts_piece);
	const uint32_t pieces       = facts_pieces + head.packets;
	if (head.piece >= pieces || head.sent_so_far > pieces || data.empty() || data.size() > PIECE_BYTES) {
		return false;
	}
	// Facts are cut the same way on both sides, so the size of each piece is known.
	return head.piece >= facts_pieces || data.size() == std::min<size_t>(head.facts_bytes - head.piece * size_t {head.facts_piece}, head.facts_piece);
}

size_t WriteAsk(const Ask& ask, std::span<uint8_t> body) {
	ByteWriter w(body);
	w.U32(ask.stamp_us);
	w.U32(ask.echo_us);
	w.U32(ask.picture);
	w.U8(ask.count);
	for (size_t i = 0; i < ask.count; i++) {
		w.U16(ask.ranges[i].first);
		w.U16(ask.ranges[i].count);
	}
	return w.Ok() ? w.Written() : 0;
}

bool ReadAsk(std::span<const uint8_t> body, Ask& ask) {
	ByteReader r(body);
	ask.stamp_us = r.U32();
	ask.echo_us  = r.U32();
	ask.picture  = r.U32();
	ask.count    = r.U8();
	uint32_t end = 0;
	for (size_t i = 0; i < ask.count; i++) {
		auto& range = ask.ranges[i];
		range.first = r.U16();
		range.count = r.U16();
		// In order and apart, so that one question is never more work than the picture has pieces.
		if (range.count == 0 || range.first < end) {
			return false;
		}
		end = static_cast<uint32_t>(range.first) + range.count;
	}
	return r.Ok() && ask.count != 0;
}

size_t WriteReports(const Reports& reports, std::span<uint8_t> body) {
	const size_t count = std::min<size_t>(reports.count, Reports::MAX_COUNT);
	ByteWriter   w(body);
	w.U32(reports.stamp_us);
	w.U32(reports.echo_us);
	w.U16(reports.room);
	w.U8(static_cast<uint8_t>(count));
	w.U8(REPORT_BYTES);
	for (size_t i = 0; i < count; i++) {
		const auto& one = reports.list[i];
		w.U32(one.picture);
		w.U8(static_cast<uint8_t>((one.whole ? 1 : 0) | (one.usable ? 2 : 0)));
		w.U16(one.pieces);
		w.U16(one.here);
		w.U16(one.lost);
		w.U16(one.asked);
		w.U32(one.on_way_us);
		w.U32(one.waited_us);
		w.U32(one.behind_us);
		w.U32(one.arrived_us);
		w.U32(one.arrived_bytes);
	}
	return w.Ok() ? w.Written() : 0;
}

bool ReadReports(std::span<const uint8_t> body, Reports& reports) {
	ByteReader r(body);
	reports.stamp_us       = r.U32();
	reports.echo_us        = r.U32();
	reports.room           = r.U16();
	reports.count          = r.U8();
	const uint8_t one_size = r.U8(); // a later build may say more about each picture
	if (!r.Ok() || reports.count > Reports::MAX_COUNT || one_size < REPORT_BYTES) {
		return false;
	}
	for (size_t i = 0; i < reports.count; i++) {
		ByteReader e(r.Bytes(one_size));
		auto&      one    = reports.list[i];
		one.picture       = e.U32();
		const uint8_t how = e.U8();
		one.whole         = (how & 1u) != 0;
		one.usable        = (how & 2u) != 0;
		one.pieces        = e.U16();
		one.here          = e.U16();
		one.lost          = e.U16();
		one.asked         = e.U16();
		one.on_way_us     = e.U32();
		one.waited_us     = e.U32();
		one.behind_us     = e.U32();
		one.arrived_us    = e.U32();
		one.arrived_bytes = e.U32();
		if (!r.Ok() || !e.Ok() || one.picture == 0 || one.pieces == 0 || one.here > one.pieces || one.lost > one.pieces || one.asked > one.pieces ||
		    one.arrived_bytes > one.pieces * PIECE_BYTES * 4) {
			return false;
		}
	}
	return true;
}

} // namespace KytyLink
