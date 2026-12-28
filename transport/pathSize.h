#ifndef KYTYLINK_TRANSPORT_PATHSIZE_H_
#define KYTYLINK_TRANSPORT_PATHSIZE_H_

#include "protocol/clock.h"
#include "protocol/datagram.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace KytyLink {

// Finds the largest datagram that gets through to the other end, as RFC 8899 does: begins with a size that every network carries, tries larger ones
// while the rest goes on, and goes down when those of the found size stop arriving. A VPN takes 28 to 80 bytes off, for instance. What routers say
// about it does not count, since anybody can forge that: only the other end's answers do, and they are sealed.
//
// Each end has one, which also answers the other's. Its datagrams are on Channel::Control, which has no others. One caller at a time.
class PathSize {
public:
	static constexpr size_t LEAST = 1200; // with its headers less than the 1,280 bytes that IPv6 demands of every network

	// The largest datagram to send now.
	[[nodiscard]] size_t Bytes() const { return m_good; }

	// Every datagram that was opened, since they show that the way is not simply dead. True: it was for this object.
	bool Receive(uint64_t now_us, const Opened& message);
	// This machine did not even send one of so many bytes: UdpSocket::TakeTooLarge.
	void TooLarge(uint64_t now_us, size_t bytes);

	// Fills in the next datagram that is due and returns its size, 0 when none is.
	size_t                 Next(uint64_t now_us, DatagramEnd& end, std::span<uint8_t> datagram);
	[[nodiscard]] uint64_t NextDue() const { return m_answer || m_ask ? 0 : m_due; }

private:
	enum class Kind : uint8_t { Try = 1, Here = 2 }; // of the datagram; both begin with the number of the try
	static constexpr uint32_t NO_SIZE = 0; // the number of one that only asks whether the way is there

	void Choose(uint64_t now_us);
	void NotThrough(uint64_t now_us, size_t bytes);

	size_t   m_good = LEAST;
	size_t   m_bad  = MAX_DATAGRAM + 1; // this and more does not get through, or is not ours
	uint64_t m_look_again = NEVER;      // when to forget m_bad

	size_t   m_trying   = 0; // 0: nothing
	uint32_t m_number   = 0; // of the size that is tried
	uint32_t m_times    = 0; // it was not answered
	uint64_t m_tried_at = 0;
	uint64_t m_due      = 0;
	uint64_t m_heard_at = 0;

	bool     m_ask           = false; // with a small one as well: the other end may send nothing else that fits, and then silence says nothing
	bool     m_answer        = false;
	uint32_t m_answer_number = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_PATHSIZE_H_
