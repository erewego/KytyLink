#include "protocol/greeting.h"

#include "protocol/text.h"

#include <algorithm>

namespace KytyLink {

GreetingWriter::GreetingWriter(std::span<uint8_t> out): m_writer(out.first(std::min(out.size(), MAX_CONTROL))) {
	m_writer.U32(CONTROL_MAGIC);
	m_writer.U16(static_cast<uint16_t>(ControlKind::Greeting));
	m_writer.U16(0); // the size, at the end
}

void GreetingWriter::Bytes(Capability id, std::span<const uint8_t> value) {
	m_ok = m_ok && value.size() <= UINT16_MAX;
	if (m_ok) {
		m_writer.U16(static_cast<uint16_t>(id));
		m_writer.U16(static_cast<uint16_t>(value.size()));
		m_writer.Bytes(value);
	}
}

void GreetingWriter::Number(Capability id, uint64_t value) {
	m_writer.U16(static_cast<uint16_t>(id));
	m_writer.U16(8);
	m_writer.U64(value);
}

void GreetingWriter::Text(Capability id, std::span<const char> value) {
	Bytes(id, {reinterpret_cast<const uint8_t*>(value.data()), value.size()});
}

void GreetingWriter::List(Capability id, std::span<const uint16_t> values) {
	m_ok = m_ok && values.size() <= UINT16_MAX / 2;
	if (m_ok) {
		m_writer.U16(static_cast<uint16_t>(id));
		m_writer.U16(static_cast<uint16_t>(values.size() * 2));
		for (const uint16_t v: values) {
			m_writer.U16(v);
		}
	}
}

size_t GreetingWriter::Finish() {
	constexpr size_t ENTRY_BYTES = 4; // without its value
	size_t           missing     = (GREETING_BYTES - m_writer.Written() % GREETING_BYTES) % GREETING_BYTES;
	if (missing != 0) {
		missing += missing < ENTRY_BYTES ? GREETING_BYTES : 0;
		m_writer.U16(static_cast<uint16_t>(Capability::Padding));
		m_writer.U16(static_cast<uint16_t>(missing - ENTRY_BYTES));
		for (size_t i = ENTRY_BYTES; i < missing; i++) {
			m_writer.U8(0);
		}
	}
	if (!m_ok || !m_writer.Ok()) {
		return 0;
	}
	m_writer.SetU16(CONTROL_HEAD_BYTES - 2, m_writer.Written() - CONTROL_HEAD_BYTES);
	return m_writer.Written();
}

bool GreetingReader::Read(std::span<const uint8_t> greeting) {
	m_entries = {};
	std::span<const uint8_t> entries;
	if (!ReadControl(greeting, ControlKind::Greeting, entries)) {
		return false;
	}
	ByteReader r(entries);
	while (r.Ok() && r.Left() != 0) {
		r.U16();
		r.Bytes(r.U16());
	}
	if (r.Ok()) {
		m_entries = entries;
	}
	return r.Ok();
}

bool GreetingReader::Find(Capability id, std::span<const uint8_t>& value) const {
	ByteReader r(m_entries);
	while (r.Left() != 0) {
		const uint16_t one   = r.U16();
		const auto     bytes = r.Bytes(r.U16());
		if (one == static_cast<uint16_t>(id)) {
			value = bytes;
			return true;
		}
	}
	return false;
}

bool GreetingReader::Has(Capability id) const {
	std::span<const uint8_t> value;
	return Find(id, value);
}

uint64_t GreetingReader::Number(Capability id, uint64_t otherwise) const {
	std::span<const uint8_t> value;
	if (!Find(id, value) || value.empty() || value.size() > 8) {
		return otherwise;
	}
	uint64_t number = 0;
	for (size_t i = 0; i < value.size(); i++) {
		number |= static_cast<uint64_t>(value[i]) << (8u * i);
	}
	return number;
}

size_t GreetingReader::Text(Capability id, std::span<char> text) const {
	std::span<const uint8_t> value;
	(void)Find(id, value);
	return PlainText(value, text);
}

size_t GreetingReader::List(Capability id, std::span<uint16_t> values) const {
	std::span<const uint8_t> value;
	if (!Find(id, value) || value.size() % 2 != 0) {
		return 0;
	}
	ByteReader   r(value);
	const size_t count = std::min(value.size() / 2, values.size());
	for (size_t i = 0; i < count; i++) {
		values[i] = r.U16();
	}
	return count;
}

} // namespace KytyLink
