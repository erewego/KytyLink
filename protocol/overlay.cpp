#include "protocol/overlay.h"

#include "protocol/overlayCode.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace KytyLink {

namespace {

enum class HeadItem : uint16_t { Number = 1, Size = 2, Part = 3, CodedBytes = 4, WantsInput = 5, Apart = 6 };
enum class PieceItem : uint16_t { Number = 1, Offset = 2, Bytes = 3 };

constexpr size_t AROUND_PIECE = CONTROL_HEAD_BYTES + 3 * 4 + 2 * 4;
static_assert(AROUND_PIECE + OVERLAY_PIECE_BYTES <= MAX_CONTROL);

constexpr uint64_t MostCoded(uint64_t pixels) {
	return 1 + pixels * 4;
}
static_assert(MostCoded(MAX_OVERLAY_PIXELS) <= UINT32_MAX);

bool IsRight(const OverlayHead& h) {
	if (h.number == 0) {
		return false;
	}
	if (h.width == 0) {
		return h == OverlayHead {.number = h.number};
	}
	if (h.width > MAX_OVERLAY_SIZE || h.height > MAX_OVERLAY_SIZE || h.height == 0 || uint64_t {h.width} * h.height > MAX_OVERLAY_PIXELS) {
		return false;
	}
	const auto& a = h.apart;
	if (a.width == 0 ? a != OverlayArea {} : a.height == 0 || a.x >= h.width || a.y >= h.height || a.width > h.width - a.x || a.height > h.height - a.y || a.width_mm > MAX_FIGURES_MM) {
		return false;
	}
	if (h.part_width == 0) {
		return h.part_height == 0 && h.x == 0 && h.y == 0 && h.coded_bytes == 0;
	}
	return h.part_height != 0 && h.x < h.width && h.y < h.height && h.part_width <= h.width - h.x && h.part_height <= h.height - h.y && h.coded_bytes != 0 &&
	       h.coded_bytes <= MostCoded(uint64_t {h.part_width} * h.part_height);
}

bool IsWhole(const OverlayHead& h) {
	return h.part_width == h.width && h.part_height == h.height;
}

bool IsRight(const OverlayPiece& p) {
	return p.number != 0 && !p.bytes.empty() && p.bytes.size() <= OVERLAY_PIECE_BYTES;
}

} // namespace

size_t WriteOverlayHead(const OverlayHead& head, std::span<uint8_t> out) {
	return !IsRight(head) ? 0 : WriteControl(ControlKind::Overlay, out, [&](ByteWriter& w) {
		EntryWriter<HeadItem> e(w);
		e.Add(HeadItem::Number).U32(head.number);
		e.Add(HeadItem::Size).U32(head.width);
		w.U32(head.height);
		e.Add(HeadItem::Part).U32(head.x);
		w.U32(head.y);
		w.U32(head.part_width);
		w.U32(head.part_height);
		e.Add(HeadItem::CodedBytes).U32(head.coded_bytes);
		e.Add(HeadItem::WantsInput).U8(head.wants_input ? 1 : 0);
		if (head.apart.width != 0) {
			e.Add(HeadItem::Apart).U32(head.apart.x);
			w.U32(head.apart.y);
			w.U32(head.apart.width);
			w.U32(head.apart.height);
			w.U8(static_cast<uint8_t>(head.apart.at));
			w.U32(head.apart.width_mm);
		}
		e.End();
	});
}

bool ReadOverlayHead(std::span<const uint8_t> message, OverlayHead& head) {
	std::span<const uint8_t> entries;
	OverlayHead              h;
	const bool               ok = ReadControl(message, ControlKind::Overlay, entries) && ReadEntries<HeadItem>(entries, [&](HeadItem id, ByteReader& v) {
		switch (id) {
			case HeadItem::Number: h.number = v.U32(); break;
			case HeadItem::Size:
				h.width  = v.U32();
				h.height = v.U32();
				break;
			case HeadItem::Part:
				h.x           = v.U32();
				h.y           = v.U32();
				h.part_width  = v.U32();
				h.part_height = v.U32();
				break;
			case HeadItem::CodedBytes: h.coded_bytes = v.U32(); break;
			case HeadItem::WantsInput: h.wants_input = v.Flag(); break;
			case HeadItem::Apart:
				h.apart.x      = v.U32();
				h.apart.y      = v.U32();
				h.apart.width  = v.U32();
				h.apart.height = v.U32();
				if (const uint8_t at = v.U8(); at < static_cast<uint8_t>(OverlayAt::Count)) { // (another place than these: in view)
					h.apart.at = static_cast<OverlayAt>(at);
				}
				h.apart.width_mm = v.U32();
				break;
			default: return false;
		}
		return true;
	}) && IsRight(h);
	head = ok ? h : OverlayHead {};
	return ok;
}

size_t WriteOverlayPiece(const OverlayPiece& piece, std::span<uint8_t> out) {
	return !IsRight(piece) ? 0 : WriteControl(ControlKind::OverlayPiece, out, [&](ByteWriter& w) {
		EntryWriter<PieceItem> e(w);
		e.Add(PieceItem::Number).U32(piece.number);
		e.Add(PieceItem::Offset).U32(piece.offset);
		e.Add(PieceItem::Bytes).Bytes(piece.bytes);
		e.End();
	});
}

bool ReadOverlayPiece(std::span<const uint8_t> message, OverlayPiece& piece) {
	std::span<const uint8_t> entries;
	OverlayPiece             p;
	const bool ok = ReadControl(message, ControlKind::OverlayPiece, entries) && ReadEntries<PieceItem>(entries, [&](PieceItem id, ByteReader& v) {
		switch (id) {
			case PieceItem::Number: p.number = v.U32(); break;
			case PieceItem::Offset: p.offset = v.U32(); break;
			case PieceItem::Bytes: p.bytes = v.Rest(); break;
			default: return false;
		}
		return true;
	}) && IsRight(p);
	piece = ok ? p : OverlayPiece {};
	return ok;
}

bool OverlaySender::Begin(OverlayHead head, std::span<const uint8_t> coded) {
	head.number = m_head.number + 1;
	if (!Done() || !IsRight(head) || coded.size() != head.coded_bytes) {
		return false;
	}
	m_head     = head;
	m_coded    = coded;
	m_at       = 0;
	m_head_due = true;
	return true;
}

size_t OverlaySender::Next(std::span<uint8_t> out) {
	if (m_head_due) {
		const size_t size = WriteOverlayHead(m_head, out);
		m_head_due        = size == 0;
		return size;
	}
	const auto   bytes = m_coded.subspan(m_at, std::min(m_coded.size() - m_at, OVERLAY_PIECE_BYTES));
	const size_t size  = WriteOverlayPiece({m_head.number, static_cast<uint32_t>(m_at), bytes}, out);
	m_at += size != 0 ? bytes.size() : 0;
	return size;
}

OverlayReceiver::Got OverlayReceiver::Receive(std::span<const uint8_t> message) {
	ControlHead head;
	if (!ReadControlHead(message, head)) {
		return Got::Nothing;
	}
	if (head.kind == static_cast<uint16_t>(ControlKind::Overlay)) {
		OverlayHead h;
		return ReadOverlayHead(message, h) ? Begin(h) : Got::Broken;
	}
	if (head.kind != static_cast<uint16_t>(ControlKind::OverlayPiece)) {
		return Got::Nothing;
	}
	OverlayPiece piece;
	if (!ReadOverlayPiece(message, piece) || m_arriving.number == 0 || piece.number != m_arriving.number || piece.offset != m_here ||
	    piece.bytes.size() > m_arriving.coded_bytes - m_here) {
		return Got::Broken;
	}
	if (!m_no_room) {
		std::memcpy(m_coded.Data() + m_here, piece.bytes.data(), piece.bytes.size());
	}
	m_here += piece.bytes.size();
	return m_here == m_arriving.coded_bytes ? Finish() : Got::Nothing;
}

OverlayReceiver::Got OverlayReceiver::Begin(const OverlayHead& head) {
	const bool same_size = head.width == m_width && head.height == m_height;
	if (m_arriving.number != 0 || head.number != m_number + 1 || (!same_size && head.width != 0 && !IsWhole(head))) {
		return Got::Broken;
	}
	m_number = head.number;
	if (head.width == 0) {
		m_width   = 0;
		m_height  = 0;
		m_no_room = false;
		ShowNothing();
		return Got::Change;
	}
	if (!same_size) { // until all of it is here, the one who takes them goes on showing the last one
		m_change = {};
		m_due    = false;
		m_width  = head.width;
		m_height = head.height;
	}
	if (head.part_width == 0) {
		if (m_no_room) {
			return Got::Nothing;
		}
		m_change.wants_input = head.wants_input;
		m_change.apart       = head.apart;
		m_due                = true;
		return Got::Change;
	}
	m_arriving = head;
	m_here     = 0;
	if (IsWhole(head)) {
		m_no_room = false;
	}
	if (!m_no_room && !(m_pixels.AtLeast(size_t {head.width} * head.height * 4) && m_coded.AtLeast(head.coded_bytes))) {
		m_no_room = true;
		ShowNothing();
		return Got::NoRoom;
	}
	return Got::Nothing;
}

OverlayReceiver::Got OverlayReceiver::Finish() {
	const OverlayHead h      = std::exchange(m_arriving, {});
	const size_t      stride = size_t {h.width} * 4;
	if (m_no_room) { // it was only counted
		return Got::Nothing;
	}
	if (!DecodeOverlay(std::span<const uint8_t>(m_coded.Data(), h.coded_bytes), h.part_width, h.part_height,
	                   m_pixels.Data() + stride * h.y + size_t {h.x} * 4, stride)) {
		m_no_room = true;
		ShowNothing();
		return Got::Broken;
	}
	Changed(h.x, h.y, h.part_width, h.part_height);
	m_change.wants_input = h.wants_input;
	m_change.apart       = h.apart;
	return Got::Change;
}

void OverlayReceiver::ShowNothing() {
	m_change = {};
	m_due    = true;
	m_pixels.Release();
	m_coded.Release();
}

void OverlayReceiver::Changed(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
	auto& c = m_change;
	if (c.part_width != 0) { // one rectangle around both
		const uint32_t right  = std::max(c.x + c.part_width, x + width);
		const uint32_t bottom = std::max(c.y + c.part_height, y + height);
		x                     = std::min(x, c.x);
		y                     = std::min(y, c.y);
		width                 = right - x;
		height                = bottom - y;
	}
	c.width       = m_width;
	c.height      = m_height;
	c.x           = x;
	c.y           = y;
	c.part_width  = width;
	c.part_height = height;
	m_due         = true;
}

bool OverlayReceiver::Take(std::span<uint8_t> room, OverlayChange& change) {
	if (!m_due) {
		return false;
	}
	change = m_change;
	if (room.size() < change.Bytes()) {
		return true;
	}
	const size_t stride = size_t {m_width} * 4, row = size_t {change.part_width} * 4;
	for (uint32_t y = 0; y < change.part_height; y++) {
		std::memcpy(room.data() + row * y, m_pixels.Data() + stride * (change.y + y) + size_t {change.x} * 4, row);
	}
	m_change.x           = 0;
	m_change.y           = 0;
	m_change.part_width  = 0;
	m_change.part_height = 0;
	m_due                = false;
	return true;
}

void OverlayReceiver::TakeAllAgain() {
	if (m_change.width != 0) {
		Changed(0, 0, m_width, m_height);
	}
}

} // namespace KytyLink
