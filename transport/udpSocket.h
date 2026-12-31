#ifndef KYTYLINK_TRANSPORT_UDPSOCKET_H_
#define KYTYLINK_TRANSPORT_UDPSOCKET_H_

#include "transport/address.h"
#include "transport/datagramBatch.h"
#include "transport/error.h"
#include "transport/system.h"

#include <cstddef>
#include <cstdint>
#include <utility>

namespace KytyLink {

struct UdpSettings {
	Address local;                     // port 0: the system chooses one
	size_t  receive_bytes = 4u << 20u; // three pictures of the largest kind: a thread may oversleep by some milliseconds
	size_t  send_bytes    = 1u << 20u; // less than one: what waits in it is late already
	bool    marked        = false;     // as moving pictures, for the queues of the network. Not by itself: where it was measured more was lost with it (udpSocketLinux.cpp)
	bool    in_groups     = true;      // else a call for each datagram; to measure what the groups bring
};

// What the system gave.
struct UdpGot {
	size_t receive_bytes = 0;
	size_t send_bytes    = 0;
	bool   whole         = false; // no datagram is cut up on its way, and what routers say about sizes is not listened to
	bool   marked        = false;
	bool   stamped       = false; // it notes when each datagram came (DatagramBatch::Came). Linux and Android do, Windows only with some network cards, and there it is not asked for
};

struct UdpCounts {
	uint64_t sent          = 0;
	uint64_t not_sent      = 0; // the system had no room for them
	uint64_t too_large     = 0; // for the network that this machine is in
	uint64_t send_calls    = 0;
	uint64_t received      = 0;
	uint64_t receive_calls = 0;
	uint64_t dropped       = 0; // that came, but too many waited already, for a thread that did not take them. Known with the next one that is received; Linux only
};

// Never waits (Sleeper does), and knows nothing of what is in a datagram. One thread at a time.
class UdpSocket {
public:
	UdpSocket() = default;
	~UdpSocket() { Close(); }
	UdpSocket(const UdpSocket&)            = delete;
	UdpSocket& operator=(const UdpSocket&) = delete;

	bool Open(const UdpSettings& settings, Error& error);
	// From now on only datagrams from there are let in. That is not a check of who sent them: the cipher does that.
	bool Connect(const Address& to, Error& error);
	void Close();

	// How many of the batch went out. Fewer than all without an error: the system's buffer is full, and the rest had better be counted as
	// lost than wait; or some were too large, which TakeTooLarge tells. Before Connect with `to`.
	size_t Send(const DatagramBatch& batch, Error& error) { return SendTo(nullptr, batch, error); }
	size_t SendTo(const Address* to, const DatagramBatch& batch, Error& error);
	// The size of the smallest datagram that was too large for this machine's network since the last call, for PathSize; 0: none was.
	size_t TakeTooLarge() { return std::exchange(m_too_large, 0); }
	// Fills the batch with what is there. While it comes back full there may be more.
	size_t Receive(DatagramBatch& batch, Error& error);

	[[nodiscard]] Address          Local() const { return System::LocalAddress(m_socket); }
	[[nodiscard]] const UdpGot&    Got() const { return m_got; }
	[[nodiscard]] const UdpCounts& Counts() const { return m_counts; }

private:
	friend class Sleeper;

	// What became of one call.
	enum class Sent : uint8_t {
		Some,
		Group,    // its first group was refused as one: its datagrams may go one by one
		TooLarge, // its first datagram
		Full,
		Failed
	};
	// From datagram `first` on, in groups from `groups_from` on. `count`: how many went, or are in the group that was refused.
	Sent SendSome(const System::SocketAddress& to, const DatagramBatch& batch, size_t first, size_t groups_from, size_t& count, int& code);
	// How many from `first` on the system can send as one: neighbours of one size, and a smaller one behind them.
	[[nodiscard]] size_t GroupAt(const DatagramBatch& batch, size_t first, size_t groups_from) const;
	// Linux: how far the time of day, by which the system notes when a datagram came, is ahead of NowUs. False: it was set just now, or this thread was held up between the two.
	bool Apart(int64_t& us);

	System::Socket m_socket     = System::NO_SOCKET;
	bool           m_connected  = false;
	bool           m_in_groups  = true;
	bool           m_as_one     = true;   // those of one size go as one large one, which the system or the network card cuts
	uint32_t       m_bad_groups = 0;      // in a row that were refused though each of their datagrams went alone
	size_t         m_too_large  = 0;
	bool           m_mark      = false;   // still to be done
	int64_t        m_apart_us  = 0;       // Apart, the last time
	uint32_t       m_dropped   = 0;       // as the system counts, which wraps around
	void*          m_event     = nullptr; // Windows: something came
	void*          m_marking   = nullptr; // Windows
	UdpGot         m_got;
	UdpCounts      m_counts;
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_UDPSOCKET_H_
