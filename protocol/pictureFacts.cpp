#include "protocol/pictureFacts.h"

#include "protocol/entries.h"

namespace KytyLink {

namespace {

enum class Fact : uint16_t { Frame = 1, Coding = 2, CodedSize = 3, FlatSize = 4, EyeSize = 5, HeadsetState = 6, Head = 7, Lenses = 8, Tables = 9, CodeTime = 10, Joined = 11, Bits = 12, Due = 13 };

bool IsRight(const PictureFacts& f) {
	const bool coded = f.coded_width != 0 && f.coded_height != 0;
	const bool flat  = f.flat_width != 0 && f.flat_height != 0;
	const bool eyes  = f.eye_width != 0 && f.eye_height != 0;
	const bool none  = f.flat_width == 0 && f.flat_height == 0 && f.eye_width == 0 && f.eye_height == 0;
	const bool sizes = none || (flat && f.eye_width == 0 && f.eye_height == 0) || (eyes && f.flat_width == 0 && f.flat_height == 0);
	const bool inside = f.flat_width <= f.coded_width && f.flat_height <= f.coded_height && uint64_t {f.eye_width} * 2 <= f.coded_width &&
	                    f.eye_height <= f.coded_height;
	const bool tables = (f.columns == 0) == (f.rows == 0) && f.columns <= MAX_TABLE && f.rows <= MAX_TABLE && (f.columns == 0 || eyes);
	const bool bits   = f.bits >= USUAL_BITS && f.bits <= MOST_BITS;
	return sizes && inside && tables && bits && (coded || (none && f.coded_width == 0 && f.coded_height == 0)) && f.coded_width <= MAX_PICTURE_SIZE &&
	       f.coded_height <= MAX_PICTURE_SIZE && f.codec != Codec {} && f.colour != Colour {} && (!f.head || IsRight(*f.head)) &&
	       (!f.lenses || IsRight(*f.lenses));
}

// In order, each once, and the first piece belongs to none before it.
template <typename At>
bool AreRight(size_t count, At at) {
	uint32_t before = 0;
	for (size_t i = 0; i < count; i++) {
		if (at(i) <= before || at(i) >= MAX_PACKETS) {
			return false;
		}
		before = at(i);
	}
	return count <= MAX_JOINED;
}

} // namespace

size_t WritePictureFacts(const PictureFacts& f, std::span<const uint16_t> tables, std::span<uint8_t> out, std::span<const uint16_t> joined) {
	if (!IsRight(f) || tables.size() != f.Tables() || !AreRight(joined.size(), [&](size_t i) { return joined[i]; })) {
		return 0;
	}
	ByteWriter w(out);
	WriteBlock<Fact>(w, [&](EntryWriter<Fact>& e) {
		const auto size = [&](Fact id, uint32_t width, uint32_t height) {
			if (width != 0) {
				e.Add(id).U32(width);
				w.U32(height);
			}
		};
		e.Add(Fact::Frame).U64(f.frame);
		e.Add(Fact::Coding).U16(static_cast<uint16_t>(f.codec));
		w.U16(static_cast<uint16_t>(f.colour));
		size(Fact::CodedSize, f.coded_width, f.coded_height);
		size(Fact::FlatSize, f.flat_width, f.flat_height);
		size(Fact::EyeSize, f.eye_width, f.eye_height);
		if (f.headset_state != 0) {
			e.Add(Fact::HeadsetState).U64(f.headset_state);
		}
		if (f.head) {
			WritePose(*f.head, e.Add(Fact::Head));
		}
		if (f.lenses) {
			WriteLenses(*f.lenses, e.Add(Fact::Lenses));
		}
		size(Fact::Tables, f.columns, f.rows);
		e.Add(Fact::CodeTime).U32(f.code_us);
		if (f.bits != USUAL_BITS) {
			e.Add(Fact::Bits).U8(static_cast<uint8_t>(f.bits));
		}
		if (f.due_us) {
			e.Add(Fact::Due).U32(*f.due_us);
		}
		if (!joined.empty()) {
			e.Add(Fact::Joined);
			for (const uint16_t piece: joined) {
				w.U16(piece);
			}
		}
	});
	for (const uint16_t place: tables) {
		w.U16(place);
	}
	return w.Ok() ? w.Written() : 0;
}

bool ReadPictureFacts(std::span<const uint8_t> in, PictureFacts& facts, std::span<const uint8_t>& tables, std::span<const uint8_t>* joined) {
	PictureFacts f;
	std::span<const uint8_t> pieces;
	ByteReader   r(in);
	const auto   entries = r.Bytes(r.U16());
	facts                = {};
	tables               = {};
	if (joined != nullptr) {
		*joined = {};
	}
	const bool read      = r.Ok() && ReadEntries<Fact>(entries, [&](Fact id, ByteReader& v) {
		const auto size = [&](uint32_t& width, uint32_t& height) {
			width  = v.U32();
			height = v.U32();
		};
		switch (id) {
			case Fact::Frame: f.frame = v.U64(); break;
			case Fact::Coding:
				f.codec  = static_cast<Codec>(v.U16());
				f.colour = static_cast<Colour>(v.U16());
				break;
			case Fact::CodedSize: size(f.coded_width, f.coded_height); break;
			case Fact::FlatSize: size(f.flat_width, f.flat_height); break;
			case Fact::EyeSize: size(f.eye_width, f.eye_height); break;
			case Fact::HeadsetState: f.headset_state = v.U64(); break;
			case Fact::Head: f.head = ReadPose(v); break;
			case Fact::Lenses: f.lenses = ReadLenses(v); break;
			case Fact::Tables: size(f.columns, f.rows); break;
			case Fact::CodeTime: f.code_us = v.U32(); break;
			case Fact::Joined: pieces = v.Rest(); break;
			case Fact::Bits: f.bits = v.U8(); break;
			case Fact::Due: f.due_us = v.U32(); break;
			default: return false;
		}
		return true;
	});
	if (!read || !IsRight(f) || r.Left() != f.Tables() * 2 || pieces.size() % 2 != 0 ||
	    !AreRight(pieces.size() / 2, [&](size_t i) { return TablePlace(pieces, i); })) {
		return false;
	}
	facts  = f;
	tables = r.Rest();
	if (joined != nullptr) {
		*joined = pieces;
	}
	return true;
}

uint16_t TablePlace(std::span<const uint8_t> tables, size_t i) {
	return i < tables.size() / 2 ? static_cast<uint16_t>(tables[i * 2] | tables[i * 2 + 1] << 8u) : uint16_t {0};
}

} // namespace KytyLink
