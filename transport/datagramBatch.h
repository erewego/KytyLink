#ifndef KYTYLINK_TRANSPORT_DATAGRAMBATCH_H_
#define KYTYLINK_TRANSPORT_DATAGRAMBATCH_H_

#include "protocol/datagram.h"
#include "transport/address.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace KytyLink {

// Datagrams that go through one call of the system. 48 KB: not for the stack of a small thread.
class DatagramBatch {
public:
	static constexpr size_t MOST = 32; // three of PictureSender's groups

	// Where the next one is written, for PictureSender::Next and its like; empty when there are MOST.
	std::span<uint8_t> Next() { return m_count < MOST ? Place(m_count) : std::span<uint8_t> {}; }
	void               Add(size_t bytes, const Address& from = {}, uint64_t came_us = 0) {
		if (m_count < MOST) {
			m_came[m_count]   = came_us;
			m_sizes[m_count]  = static_cast<uint16_t>(std::min(bytes, MAX_DATAGRAM));
			m_from[m_count++] = from;
		}
	}
	void Clear() { m_count = 0; }

	[[nodiscard]] size_t                   Count() const { return m_count; }
	[[nodiscard]] bool                     Full() const { return m_count == MOST; }
	std::span<uint8_t>                     operator[](size_t i) { return Place(i).first(m_sizes[i]); }
	[[nodiscard]] std::span<const uint8_t> operator[](size_t i) const { return std::span(m_bytes).subspan(i * MAX_DATAGRAM, m_sizes[i]); }
	// Whom a received one is from, when the socket is not connected.
	[[nodiscard]] const Address& From(size_t i) const { return m_from[i]; }
	// When the system had a received one, by NowUs: it may have waited since then for the thread that takes it. 0: it does not say.
	[[nodiscard]] uint64_t Came(size_t i) const { return m_came[i]; }

private:
	friend class UdpSocket;

	std::span<uint8_t> Place(size_t i) { return std::span(m_bytes).subspan(i * MAX_DATAGRAM, MAX_DATAGRAM); }

	std::array<uint8_t, MOST * MAX_DATAGRAM> m_bytes = {};
	std::array<uint16_t, MOST>               m_sizes = {};
	std::array<Address, MOST>                m_from  = {};
	std::array<uint64_t, MOST>               m_came  = {};
	size_t                                   m_count = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_DATAGRAMBATCH_H_
