#ifndef KYTYLINK_PROTOCOL_ENTRIES_H_
#define KYTYLINK_PROTOCOL_ENTRIES_H_

#include "protocol/bytes.h"

#include <cstddef>
#include <cstdint>
#include <span>

// What a message says is a list of entries: an id (16 bits), the size of its value (16 bits), the value. A later build may add
// some: an id that is not known is skipped by its size, and one that is not there leaves what was before it. An id keeps its
// meaning and its size for ever; what changes gets a new one.
namespace KytyLink {

template <typename Id>
class EntryWriter {
public:
	explicit EntryWriter(ByteWriter& out): m_out(out) {}

	// What is written to the result until the next entry is this one's value.
	ByteWriter& Add(Id id) {
		End();
		m_out.U16(static_cast<uint16_t>(id));
		m_out.U16(0);
		m_value = m_out.Written();
		return m_out;
	}
	// After the last one.
	void End() {
		if (m_value != 0) {
			m_out.SetU16(m_value - 2, m_out.Written() - m_value);
		}
	}

private:
	ByteWriter& m_out;
	size_t      m_value = 0;
};

// Calls known(id, value) for each entry, the first time an id comes. It reads the value, or returns false: not known here. An id has
// to be under 64. False: an entry is cut, or a known one has another size than what was read of it.
template <typename Id, typename Known>
bool ReadEntries(std::span<const uint8_t> entries, Known known) {
	ByteReader r(entries);
	uint64_t   seen = 0;
	while (r.Ok() && r.Left() != 0) {
		const uint16_t id = r.U16();
		ByteReader     value(r.Bytes(r.U16()));
		if (!r.Ok()) {
			return false;
		}
		if (id >= 64 || (seen >> id & 1u) != 0) {
			continue;
		}
		seen |= uint64_t {1} << id;
		if (known(static_cast<Id>(id), value) && (!value.Ok() || value.Left() != 0)) {
			return false;
		}
	}
	return r.Ok();
}

// A message that has no size of its own begins with that of its entries, so that one that was cut between two of them shows.
template <typename Id, typename Fill>
void WriteBlock(ByteWriter& w, Fill fill) {
	const size_t at = w.Written();
	w.U16(0);
	EntryWriter<Id> entries(w);
	fill(entries);
	entries.End();
	w.SetU16(at, w.Written() - at - 2);
}

// One such block and nothing after it.
template <typename Id, typename Known>
bool ReadBlock(std::span<const uint8_t> in, Known known) {
	ByteReader r(in);
	const auto entries = r.Bytes(r.U16());
	return r.Ok() && r.Left() == 0 && ReadEntries<Id>(entries, known);
}

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_ENTRIES_H_
