#ifndef KYTYLINK_PROTOCOL_BYTES_H_
#define KYTYLINK_PROTOCOL_BYTES_H_

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

// Numbers to bytes and back, little endian on every machine, never past the end. Both go on after an error, so that one look at
// Ok() at the end is enough: a writer that ran out of room writes nothing more, a reader that ran out of bytes gives zeros.
namespace KytyLink {

// Floats go in and out through memory and never as a value that a function gives or takes: with -ffast-math the compiler believes of such a
// value that it is finite, and leaves out the check of one that came from the network and is not.
static_assert(sizeof(float) == 4);
inline uint32_t FloatBits(const float& v) {
	uint32_t bits = 0;
	std::memcpy(&bits, &v, sizeof(bits));
	return bits;
}

class ByteWriter {
public:
	explicit ByteWriter(std::span<uint8_t> out): m_out(out) {}

	void U8(uint8_t v) { Number(v, 1); }
	void U16(uint16_t v) { Number(v, 2); }
	void U32(uint32_t v) { Number(v, 4); }
	void U64(uint64_t v) { Number(v, 8); }
	void F32(const float& v) { U32(FloatBits(v)); }
	void Bytes(std::span<const uint8_t> v) {
		if (Room(v.size()) && !v.empty()) {
			std::memcpy(m_out.data() + m_at, v.data(), v.size());
			m_at += v.size();
		}
	}

	// Over what was written before, for a size that is known only at the end.
	void SetU16(size_t at, size_t v) {
		m_ok = m_ok && v <= UINT16_MAX && at + 2 <= m_at;
		if (m_ok) {
			m_out[at]     = static_cast<uint8_t>(v);
			m_out[at + 1] = static_cast<uint8_t>(v >> 8u);
		}
	}

	[[nodiscard]] bool   Ok() const { return m_ok; }
	[[nodiscard]] size_t Written() const { return m_at; }

private:
	bool Room(size_t size) {
		m_ok = m_ok && size <= m_out.size() - m_at;
		return m_ok;
	}
	void Number(uint64_t v, size_t size) {
		if (Room(size)) {
			for (size_t i = 0; i < size; i++) {
				m_out[m_at++] = static_cast<uint8_t>(v >> (8u * i));
			}
		}
	}

	std::span<uint8_t> m_out;
	size_t             m_at = 0;
	bool               m_ok = true;
};

class ByteReader {
public:
	explicit ByteReader(std::span<const uint8_t> in): m_in(in) {}

	uint8_t  U8() { return static_cast<uint8_t>(Number(1)); }
	uint16_t U16() { return static_cast<uint16_t>(Number(2)); }
	uint32_t U32() { return static_cast<uint32_t>(Number(4)); }
	uint64_t U64() { return Number(8); }
	void     F32(float& v) {
		const uint32_t bits = U32();
		std::memcpy(&v, &bits, sizeof(v));
	}
	bool     Flag() { // 0 or 1, else it is an error
		const uint8_t v = U8();
		m_ok            = m_ok && v <= 1;
		return v == 1;
	}

	std::span<const uint8_t> Bytes(size_t size) {
		if (!Has(size)) {
			return {};
		}
		const auto part = m_in.subspan(m_at, size);
		m_at += size;
		return part;
	}
	std::span<const uint8_t> Rest() { return Bytes(Left()); }

	[[nodiscard]] bool   Ok() const { return m_ok; }
	[[nodiscard]] size_t Left() const { return m_in.size() - m_at; }

private:
	bool Has(size_t size) {
		m_ok = m_ok && size <= m_in.size() - m_at;
		return m_ok;
	}
	uint64_t Number(size_t size) {
		uint64_t v = 0;
		if (Has(size)) {
			for (size_t i = 0; i < size; i++) {
				v |= static_cast<uint64_t>(m_in[m_at++]) << (8u * i);
			}
		}
		return v;
	}

	std::span<const uint8_t> m_in;
	size_t                   m_at = 0;
	bool                     m_ok = true;
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_BYTES_H_
