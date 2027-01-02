#include "protocol/control.h"

#include "protocol/text.h"

namespace KytyLink {

namespace {

enum class CloseItem : uint16_t { Reason = 1, Text = 2 };
enum class PingItem : uint16_t { Number = 1, Clock = 2 };
enum class PlaceItem : uint16_t { Player = 1 };
enum class CoveredItem : uint16_t { Is = 1 };
enum class TvItem : uint16_t { Shows = 1 };

} // namespace

bool ReadControlHead(std::span<const uint8_t> first_bytes, ControlHead& head) {
	ByteReader     r(first_bytes);
	const uint32_t magic = r.U32();
	head.kind            = r.U16();
	head.size            = CONTROL_HEAD_BYTES + r.U16();
	return r.Ok() && magic == CONTROL_MAGIC && head.size <= MAX_CONTROL;
}

bool ReadControl(std::span<const uint8_t> message, ControlKind kind, std::span<const uint8_t>& entries) {
	ControlHead head;
	if (!ReadControlHead(message, head) || head.kind != static_cast<uint16_t>(kind) || head.size != message.size()) {
		return false;
	}
	entries = message.subspan(CONTROL_HEAD_BYTES);
	return true;
}

size_t WriteClose(const Close& close, std::span<uint8_t> out) {
	return WriteControl(ControlKind::Close, out, [&](ByteWriter& w) {
		EntryWriter<CloseItem> e(w);
		e.Add(CloseItem::Reason).U16(static_cast<uint16_t>(close.reason));
		const auto size = static_cast<size_t>(std::find(close.text.begin(), close.text.end(), '\0') - close.text.begin());
		e.Add(CloseItem::Text).Bytes({reinterpret_cast<const uint8_t*>(close.text.data()), size});
		e.End();
	});
}

bool ReadClose(std::span<const uint8_t> message, Close& close) {
	std::span<const uint8_t> entries;
	Close                    c;
	const bool               ok = ReadControl(message, ControlKind::Close, entries) && ReadEntries<CloseItem>(entries, [&](CloseItem id, ByteReader& v) {
		if (id == CloseItem::Reason) {
			const uint16_t reason = v.U16();
			c.reason              = reason <= static_cast<uint16_t>(CloseReason::Unpaired) ? static_cast<CloseReason>(reason) : CloseReason::Other;
		} else if (id == CloseItem::Text) {
			PlainText(v.Rest(), c.text);
		} else {
			return false;
		}
		return true;
	});
	close = ok ? c : Close {};
	return ok;
}

size_t WritePing(ControlKind ping_or_pong, uint64_t number, std::span<uint8_t> out, std::optional<uint64_t> clock_us) {
	return WriteControl(ping_or_pong, out, [&](ByteWriter& w) {
		EntryWriter<PingItem> e(w);
		e.Add(PingItem::Number).U64(number);
		if (clock_us) {
			e.Add(PingItem::Clock).U64(*clock_us);
		}
		e.End();
	});
}

bool ReadPing(std::span<const uint8_t> message, ControlKind ping_or_pong, uint64_t& number, std::optional<uint64_t>* clock_us) {
	std::span<const uint8_t> entries;
	std::optional<uint64_t>  said, clock;
	const bool ok = ReadControl(message, ping_or_pong, entries) && ReadEntries<PingItem>(entries, [&](PingItem id, ByteReader& v) {
		switch (id) {
			case PingItem::Number: said = v.U64(); break;
			case PingItem::Clock: clock = v.U64(); break;
			default: return false;
		}
		return true;
	}) && said;
	number = ok ? *said : 0;
	if (clock_us != nullptr) {
		*clock_us = ok ? clock : std::nullopt;
	}
	return ok;
}

size_t WriteRecentre(std::span<uint8_t> out) {
	return WriteControl(ControlKind::Recentre, out, [](ByteWriter&) {});
}

bool ReadRecentre(std::span<const uint8_t> message) {
	std::span<const uint8_t> entries;
	return ReadControl(message, ControlKind::Recentre, entries);
}

size_t WritePlace(uint8_t player, std::span<uint8_t> out) {
	return WriteControl(ControlKind::Place, out, [&](ByteWriter& w) {
		EntryWriter<PlaceItem> e(w);
		e.Add(PlaceItem::Player).U8(player);
		e.End();
	});
}

bool ReadPlace(std::span<const uint8_t> message, uint8_t& player) {
	std::span<const uint8_t> entries;
	std::optional<uint8_t>   said;
	const bool ok = ReadControl(message, ControlKind::Place, entries) && ReadEntries<PlaceItem>(entries, [&](PlaceItem id, ByteReader& v) {
		if (id != PlaceItem::Player) {
			return false;
		}
		said = v.U8();
		return true;
	}) && said;
	player = ok ? *said : 0;
	return ok;
}

size_t WriteTvPicture(TvShows shows, std::span<uint8_t> out) {
	return WriteControl(ControlKind::TvPicture, out, [&](ByteWriter& w) {
		EntryWriter<TvItem> e(w);
		e.Add(TvItem::Shows).U16(static_cast<uint16_t>(shows));
		e.End();
	});
}

bool ReadTvPicture(std::span<const uint8_t> message, TvShows& shows) {
	std::span<const uint8_t> entries;
	shows         = TvShows::NotSaid;
	const bool ok = ReadControl(message, ControlKind::TvPicture, entries) && ReadEntries<TvItem>(entries, [&](TvItem id, ByteReader& v) {
		if (id != TvItem::Shows) {
			return false;
		}
		shows = CheckedTvShows(v.U16());
		return true;
	});
	shows = ok ? shows : TvShows::NotSaid;
	return shows != TvShows::NotSaid;
}

size_t WriteCovered(bool covered, std::span<uint8_t> out) {
	return WriteControl(ControlKind::Covered, out, [&](ByteWriter& w) {
		EntryWriter<CoveredItem> e(w);
		e.Add(CoveredItem::Is).U8(covered ? 1 : 0);
		e.End();
	});
}

bool ReadCovered(std::span<const uint8_t> message, bool& covered) {
	std::span<const uint8_t> entries;
	std::optional<bool>      said;
	const bool ok = ReadControl(message, ControlKind::Covered, entries) && ReadEntries<CoveredItem>(entries, [&](CoveredItem id, ByteReader& v) {
		if (id != CoveredItem::Is) {
			return false;
		}
		said = v.Flag();
		return true;
	}) && said;
	covered = ok && *said;
	return ok;
}

} // namespace KytyLink
