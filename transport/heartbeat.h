#ifndef KYTYLINK_TRANSPORT_HEARTBEAT_H_
#define KYTYLINK_TRANSPORT_HEARTBEAT_H_

#include "protocol/bestWay.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace KytyLink {

// Whether the other end of a ControlWay is still there: one that vanished without a word, because it lost its network or its power, closes nothing.
// Each end asks twice a second with a Ping and answers the other's with a Pong.
//
// The connection that keeps order is the slower one to come back after a gap: each loss doubles how long TCP waits before it tries again. So every
// datagram of the other end's counts as well (Heard).
//
// The number in a Ping is the sender's clock (NowUs), and a Pong also says the clock of the one who answers. So both can tell how the two clocks
// compare, as well as the way takes equally long in both directions. One caller at a time.
class Heartbeat {
public:
	static constexpr uint64_t PING_US = 500000;
	static constexpr uint64_t GONE_US = 4000000; // longer than Wi-Fi takes to change to another access point

	explicit Heartbeat(uint64_t now_us): m_heard_at(now_us), m_ping_at(now_us) {}

	// The next message to send, 0: none is due. To be called until then, and at least each PING_US.
	size_t Next(uint64_t now_us, std::span<uint8_t> out);
	// Every message that came, directly. True: it was for this object.
	bool Receive(uint64_t now_us, std::span<const uint8_t> message);
	// Datagrams of the other end were opened (DatagramEnd::Open): nobody else can make one, and an old one is refused. Once for all that came
	// together is enough. A time a little before the last one does no harm.
	void Heard(uint64_t now_us) { m_heard_at = std::max(m_heard_at, now_us); }
	// To be asked after what is there was received, else a pause of one's own looks like the other end's.
	[[nodiscard]] bool Gone(uint64_t now_us) const { return now_us > m_heard_at + GONE_US; }

	// The shortest way there and back lately; 0: not known yet.
	[[nodiscard]] uint32_t TripUs() const;
	// What the other end's clock said when ours says `our_us`, right to within half of TripUs; 0: not known yet.
	[[nodiscard]] uint64_t TheirClock(uint64_t our_us) const { return TripUs() == 0 ? 0 : our_us - Behind(); }
	[[nodiscard]] uint64_t OurClock(uint64_t their_us) const { return TripUs() == 0 ? 0 : their_us + Behind(); }
	// For PadSoundReceiver::BestTrip, after each message that was for this object. None: not known yet.
	[[nodiscard]] std::optional<int64_t> BestTrip() const { return m_best.Trip(); }

private:
	// The last ones: clocks do not run equally fast, and a message that had to wait shows in no more than a few.
	class Least {
	public:
		void                   Note(int64_t value) { m_last[m_count++ % m_last.size()] = value; }
		[[nodiscard]] bool     Any() const { return m_count != 0; }
		[[nodiscard]] int64_t  Value() const;

	private:
		std::array<int64_t, 16> m_last  = {};
		size_t                  m_count = 0;
	};

	[[nodiscard]] uint64_t Behind() const { return static_cast<uint64_t>(m_ahead.Value() - m_trip.Value() / 2); }

	uint64_t m_heard_at;
	uint64_t m_ping_at;
	bool     m_answer        = false;
	uint64_t m_answer_number = 0;
	Least    m_trip;
	Least    m_ahead; // our clock less theirs, and the way here
	BestWay  m_best;
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_HEARTBEAT_H_
