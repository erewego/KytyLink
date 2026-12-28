#include "protocol/state.h"

#include "protocol/bytes.h"

#include <algorithm>

namespace KytyLink {

size_t SendState(Channel channel, uint8_t kind, std::span<const uint8_t> state, DatagramEnd& end, std::span<uint8_t> datagram) {
	ByteWriter w(DatagramEnd::BodyOf(datagram));
	w.Bytes(state);
	return state.empty() || !w.Ok() ? 0 : end.Seal(channel, kind, datagram, w.Written());
}

bool StateReceiver::Receive(uint64_t now_us, const Opened& message, std::span<const uint8_t>& state) {
	if (message.header.channel != m_channel || message.header.kind != m_kind || message.body.empty() || message.header.sequence <= m_sequence) {
		return false;
	}
	m_sequence = message.header.sequence;
	m_at       = std::max(m_at, now_us);
	state      = message.body;
	return true;
}

} // namespace KytyLink
