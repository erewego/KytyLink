#ifndef KYTYLINK_PROTOCOL_STATE_H_
#define KYTYLINK_PROTOCOL_STATE_H_

#include "protocol/clock.h"
#include "protocol/datagram.h"

#include <cstdint>
#include <span>

// The whole state each time, for input (pads, head, eyes) and effects (vibration, triggers): the newest counts, a lost one is
// made up for by the next. So a state must hold all that matters now; one that must not miss a short press counts presses
// instead of only saying what is held. The datagram's kind says which state it is, for instance which pad, and its sequence which
// is the newest: the sender keeps nothing, so it can be another one at any time.
namespace KytyLink {

inline constexpr size_t MAX_STATE_BYTES = MAX_BODY;

// The datagram's size; 0: empty or too big.
size_t SendState(Channel channel, uint8_t kind, std::span<const uint8_t> state, DatagramEnd& end, std::span<uint8_t> datagram);

class StateReceiver {
public:
	StateReceiver(Channel channel, uint8_t kind): m_channel(channel), m_kind(kind) {}

	// True: it is this state and newer than the last one. Its bytes are inside the message.
	bool Receive(uint64_t now_us, const Opened& message, std::span<const uint8_t>& state);
	// For what must end by itself when nothing comes any more. NEVER: none came yet.
	[[nodiscard]] uint64_t Age(uint64_t now_us) const { return m_sequence == 0 ? NEVER : LatestTime::Since(m_at, now_us); }

private:
	Channel  m_channel;
	uint8_t  m_kind;
	uint64_t m_sequence = 0; // of the newest; 0: none came yet
	uint64_t m_at       = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_STATE_H_
