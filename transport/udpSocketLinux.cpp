#include "transport/udpSocket.h"

#include "transport/sleeper.h"

#include <cerrno>
#include <cstring>
#include <ctime>
#include <netinet/in.h>
#include <netinet/udp.h>
#include <sys/socket.h>

namespace KytyLink {

namespace {

constexpr int SEGMENT = 103; // UDP_SEGMENT, which older headers do not have

// "Multimedia conferencing" (AF41, RFC 4594). Wi-Fi puts it in its class for video. The class for voice would be quicker for a few small
// packets, but sends them one by one, which a picture is too big for.
// It is no gain everywhere. With a Steam Deck on 5 GHz, 60 Mbit/s to it and 250 small packets a second from it, two tries of three seconds lost 0.04 and 2.81 % with the mark at both ends, and 0.00 and
// 0.09 % without. That is one network and few tries, so it is a switch, and off.
constexpr int VIDEO = 34 << 2;

constexpr uint64_t AT_ONCE_US = 50;   // so far apart may two looks at two clocks be to count as one
constexpr int64_t  STEP_US    = 1000; // more than two clocks drift apart between two calls: one was set. Seldom, after some seconds without a call, they did; then one batch has no times

// What the system says beside a datagram: when it came, and how many it had to throw away before that.
struct alignas(cmsghdr) BesideRoom {
	std::array<uint8_t, CMSG_SPACE(sizeof(timespec)) + CMSG_SPACE(sizeof(uint32_t))> bytes;
};
struct Beside {
	int64_t  came_us = 0; // by the time of day; 0: it does not say
	uint32_t dropped = 0;
};

int64_t Us(const timespec& time) {
	return static_cast<int64_t>(time.tv_sec) * 1000000 + time.tv_nsec / 1000;
}

Beside BesideOf(msghdr& message) {
	Beside beside;
	for (cmsghdr* c = CMSG_FIRSTHDR(&message); c != nullptr; c = CMSG_NXTHDR(&message, c)) {
		if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SO_TIMESTAMPNS && c->cmsg_len == CMSG_LEN(sizeof(timespec))) {
			timespec time;
			std::memcpy(&time, CMSG_DATA(c), sizeof(time));
			beside.came_us = Us(time);
		} else if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SO_RXQ_OVFL && c->cmsg_len == CMSG_LEN(sizeof(uint32_t))) {
			std::memcpy(&beside.dropped, CMSG_DATA(c), sizeof(beside.dropped));
		}
	}
	return beside;
}

int Buffer(System::Socket socket, int name, size_t wanted) {
	System::SetOption(socket, SOL_SOCKET, name, static_cast<int>(wanted));
	return System::GetOption(socket, SOL_SOCKET, name) / 2; // it says twice what it was asked for, its own part included
}

// What became of an earlier datagram, as somebody on the way says: nothing is wrong with the socket.
bool FromTheNetwork(int code) {
	return code == ECONNREFUSED || code == EMSGSIZE || code == EHOSTUNREACH || code == ENETUNREACH || code == ENOPROTOOPT || code == EPROTO || code == EACCES ||
	       code == EHOSTDOWN;
}

} // namespace

bool UdpSocket::Open(const UdpSettings& settings, Error& error) {
	Close();
	const bool v6 = settings.local.family == Family::V6;
	m_socket      = System::OpenSocket(false, settings.local.family, error);
	if (m_socket == System::NO_SOCKET) {
		return false;
	}
	m_in_groups         = settings.in_groups;
	m_as_one            = settings.in_groups;
	m_got.receive_bytes = static_cast<size_t>(Buffer(m_socket, SO_RCVBUF, settings.receive_bytes));
	m_got.send_bytes    = static_cast<size_t>(Buffer(m_socket, SO_SNDBUF, settings.send_bytes));
	m_got.whole         = v6 ? System::SetOption(m_socket, IPPROTO_IPV6, IPV6_MTU_DISCOVER, IPV6_PMTUDISC_PROBE)
	                         : System::SetOption(m_socket, IPPROTO_IP, IP_MTU_DISCOVER, IP_PMTUDISC_PROBE);
	if (settings.marked) {
		const int level = v6 ? IPPROTO_IPV6 : IPPROTO_IP;
		const int name  = v6 ? IPV6_TCLASS : IP_TOS;
		m_got.marked    = System::SetOption(m_socket, level, name, VIDEO) && System::GetOption(m_socket, level, name) == VIDEO;
	}
	m_got.stamped = System::SetOption(m_socket, SOL_SOCKET, SO_RXQ_OVFL, 1) && System::SetOption(m_socket, SOL_SOCKET, SO_TIMESTAMPNS, 1); // the one is not to be had without the other
	if (!System::Bind(m_socket, settings.local, error)) {
		Close();
		return false;
	}
	return true;
}

bool UdpSocket::Connect(const Address& to, Error& error) {
	const int code = System::Connect(m_socket, to);
	if (code != 0) {
		error.Set("no way to the other end", code);
	}
	m_connected = code == 0;
	return m_connected;
}

void UdpSocket::Close() {
	System::CloseSocket(m_socket);
	m_connected  = false;
	m_bad_groups = 0;
	m_too_large  = 0;
	m_dropped    = 0;
	m_got        = {};
	m_counts     = {};
}

UdpSocket::Sent UdpSocket::SendSome(const System::SocketAddress& to, const DatagramBatch& batch, size_t first, size_t groups_from, size_t& count,
                                    int& code) {
	struct alignas(cmsghdr) SegmentSize {
		std::array<uint8_t, CMSG_SPACE(sizeof(uint16_t))> bytes;
	};
	std::array<mmsghdr, DatagramBatch::MOST>     messages;
	std::array<iovec, DatagramBatch::MOST>       parts;
	std::array<SegmentSize, DatagramBatch::MOST> controls;

	size_t groups = 0;
	for (size_t i = first; i < batch.Count(); groups++) {
		const size_t group = GroupAt(batch, i, groups_from);
		msghdr       m     = {};
		m.msg_name         = to.size != 0 ? const_cast<uint8_t*>(to.bytes.data()) : nullptr;
		m.msg_namelen      = static_cast<socklen_t>(to.size);
		m.msg_iov          = &parts[i];
		m.msg_iovlen       = group;
		if (group > 1) {
			controls[groups] = {};
			m.msg_control    = controls[groups].bytes.data();
			m.msg_controllen = controls[groups].bytes.size();
			cmsghdr* c       = CMSG_FIRSTHDR(&m);
			c->cmsg_level    = IPPROTO_UDP;
			c->cmsg_type     = SEGMENT;
			c->cmsg_len      = CMSG_LEN(sizeof(uint16_t));
			const auto cut   = static_cast<uint16_t>(batch[i].size());
			std::memcpy(CMSG_DATA(c), &cut, sizeof(cut));
		}
		messages[groups] = {m, 0};
		for (const size_t end = i + group; i < end; i++) {
			parts[i] = {const_cast<uint8_t*>(batch[i].data()), batch[i].size()};
		}
	}
	// The network's answer to an earlier datagram, which anybody can forge, comes back as the error of this call, once. So only one that is still
	// there the next time is about this call.
	for (size_t again = 0; again < 1 + batch.Count(); again++) {
		m_counts.send_calls++;
		const int sent = sendmmsg(static_cast<int>(m_socket), messages.data(), m_in_groups ? static_cast<unsigned>(groups) : 1u, MSG_NOSIGNAL);
		if (sent > 0) {
			for (int i = 0; i < sent; i++) {
				const size_t group = messages[static_cast<size_t>(i)].msg_hdr.msg_iovlen;
				count += group;
				m_bad_groups = group > 1 ? 0 : m_bad_groups;
			}
			return Sent::Some;
		}
		code = errno;
		if (System::WouldWait(code) || code == ENOBUFS) {
			return Sent::Full;
		}
		if (again != 0 && code != EINTR && code != ECONNREFUSED) { // the last: nobody is there yet, and each datagram brings one
			break;
		}
	}
	const size_t group = messages[0].msg_hdr.msg_iovlen;
	if (group > 1 && (code == EIO || code == EINVAL || code == EMSGSIZE)) {
		count = group;
		return Sent::Group;
	}
	return code == EMSGSIZE ? Sent::TooLarge : code == ECONNREFUSED ? Sent::Full : Sent::Failed;
}

bool UdpSocket::Apart(int64_t& us) {
	for (int again = 0; again < 3; again++) {
		timespec       day;
		const uint64_t before = NowUs();
		if (clock_gettime(CLOCK_REALTIME, &day) != 0) {
			return false;
		}
		const uint64_t after = NowUs();
		if (after - before <= AT_ONCE_US) {
			us = Us(day) - static_cast<int64_t>(after);
			const int64_t moved = us - std::exchange(m_apart_us, us);
			return moved < STEP_US && moved > -STEP_US;
		}
	}
	return false;
}

size_t UdpSocket::Receive(DatagramBatch& batch, Error& error) {
	std::array<mmsghdr, DatagramBatch::MOST>               messages = {};
	std::array<iovec, DatagramBatch::MOST>                 parts;
	std::array<System::SocketAddress, DatagramBatch::MOST> from;
	std::array<BesideRoom, DatagramBatch::MOST>            besides;
	batch.Clear();
	for (size_t i = 0; i < messages.size(); i++) {
		parts[i]                       = {batch.Place(i).data(), MAX_DATAGRAM};
		messages[i].msg_hdr.msg_iov    = &parts[i];
		messages[i].msg_hdr.msg_iovlen = 1;
		if (m_got.stamped) {
			messages[i].msg_hdr.msg_control    = besides[i].bytes.data();
			messages[i].msg_hdr.msg_controllen = besides[i].bytes.size();
		}
		if (!m_connected) {
			messages[i].msg_hdr.msg_name    = from[i].bytes.data();
			messages[i].msg_hdr.msg_namelen = static_cast<socklen_t>(from[i].bytes.size());
		}
	}
	int count = -1;
	for (size_t again = 0; count < 0 && again < DatagramBatch::MOST; again++) {
		m_counts.receive_calls++;
		count = recvmmsg(static_cast<int>(m_socket), messages.data(), static_cast<unsigned>(messages.size()), 0, nullptr);
		if (count < 0 && errno != EINTR && !FromTheNetwork(errno)) {
			break;
		}
	}
	if (count < 0) {
		if (!System::WouldWait(errno) && errno != EINTR && !FromTheNetwork(errno)) {
			error.Set("receiving failed", errno);
		}
		return 0;
	}
	int64_t    apart = 0;
	const bool known = count != 0 && m_got.stamped && Apart(apart);
	for (size_t i = 0; i < static_cast<size_t>(count); i++) {
		const Beside beside = m_got.stamped ? BesideOf(messages[i].msg_hdr) : Beside {};
		const bool   says   = known && beside.came_us > apart;
		batch.Add(messages[i].msg_len, m_connected ? Address {} : System::FromSystem(from[i]), says ? static_cast<uint64_t>(beside.came_us - apart) : 0);
		if (beside.dropped != 0) { // while there was none it does not say so
			m_counts.dropped += beside.dropped - std::exchange(m_dropped, beside.dropped);
		}
	}
	m_counts.received += static_cast<uint64_t>(count);
	return static_cast<size_t>(count);
}

} // namespace KytyLink
