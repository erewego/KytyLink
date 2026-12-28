#include "transport/udpSocket.h"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstring>
#include <mswsock.h>

#include <qos2.h>

namespace KytyLink {

namespace {

size_t Buffer(System::Socket socket, int name, size_t wanted) {
	System::SetOption(socket, SOL_SOCKET, name, static_cast<int>(wanted));
	return static_cast<size_t>(std::max(System::GetOption(socket, SOL_SOCKET, name), 0));
}

// The first is newer: it also ignores what routers say about sizes, which anybody can forge.
bool StaysWhole(System::Socket socket, bool v6) {
	return v6 ? System::SetOption(socket, IPPROTO_IPV6, IPV6_MTU_DISCOVER, IP_PMTUDISC_PROBE) || System::SetOption(socket, IPPROTO_IPV6, IPV6_DONTFRAG, 1)
	          : System::SetOption(socket, IPPROTO_IP, IP_MTU_DISCOVER, IP_PMTUDISC_PROBE) || System::SetOption(socket, IPPROTO_IP, IP_DONTFRAGMENT, 1);
}

// Windows does not let a program without rights choose the mark, only the kind of traffic.
void* MarkAsVideo(System::Socket socket) {
	QOS_VERSION version = {1, 0};
	HANDLE      handle  = nullptr;
	QOS_FLOWID  flow    = 0;
	if (!QOSCreateHandle(&version, &handle)) {
		return nullptr;
	}
	if (!QOSAddSocketToFlow(handle, socket, nullptr, QOSTrafficTypeAudioVideo, QOS_NON_ADAPTIVE_FLOW, &flow)) {
		QOSCloseHandle(handle);
		return nullptr;
	}
	return handle;
}

} // namespace

bool UdpSocket::Open(const UdpSettings& settings, Error& error) {
	Close();
	m_socket = System::OpenSocket(false, settings.local.family, error);
	if (m_socket == System::NO_SOCKET) {
		return false;
	}
	m_in_groups         = settings.in_groups;
	m_as_one            = settings.in_groups;
	m_mark              = settings.marked;
	m_got.receive_bytes = Buffer(m_socket, SO_RCVBUF, settings.receive_bytes);
	m_got.send_bytes    = Buffer(m_socket, SO_SNDBUF, settings.send_bytes);
	m_got.whole         = StaysWhole(m_socket, settings.local.family == Family::V6);
	// Else the next Receive fails when the other end was not there for one that was sent.
	BOOL  off  = FALSE;
	DWORD none = 0;
	WSAIoctl(m_socket, SIO_UDP_CONNRESET, &off, sizeof(off), nullptr, 0, &none, nullptr, nullptr);
	m_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (m_event == nullptr || WSAEventSelect(m_socket, m_event, FD_READ) != 0) {
		error.Set("no socket", System::LastCode());
		Close();
		return false;
	}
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
		return false;
	}
	m_connected = true;
	if (m_mark) {
		m_mark       = false;
		m_marking    = MarkAsVideo(m_socket);
		m_got.marked = m_marking != nullptr;
	}
	return true;
}

void UdpSocket::Close() {
	if (m_marking != nullptr) {
		QOSCloseHandle(m_marking);
		m_marking = nullptr;
	}
	System::CloseSocket(m_socket);
	if (m_event != nullptr) {
		CloseHandle(m_event);
		m_event = nullptr;
	}
	m_connected  = false;
	m_bad_groups = 0;
	m_too_large  = 0;
	m_got        = {};
	m_counts     = {};
}

UdpSocket::Sent UdpSocket::SendSome(const System::SocketAddress& to, const DatagramBatch& batch, size_t first, size_t groups_from, size_t& count,
                                    int& code) {
	const size_t                            group = GroupAt(batch, first, groups_from);
	std::array<WSABUF, DatagramBatch::MOST> parts;
	for (size_t i = 0; i < group; i++) {
		const auto one = batch[first + i];
		parts[i]       = {static_cast<ULONG>(one.size()), reinterpret_cast<char*>(const_cast<uint8_t*>(one.data()))};
	}
	alignas(WSACMSGHDR) std::array<char, WSA_CMSG_SPACE(sizeof(DWORD))> control = {};
	WSAMSG                                                              message = {};
	message.name          = to.size != 0 ? reinterpret_cast<sockaddr*>(const_cast<uint8_t*>(to.bytes.data())) : nullptr;
	message.namelen       = to.size;
	message.lpBuffers     = parts.data();
	message.dwBufferCount = static_cast<ULONG>(group);
	if (group > 1) {
		message.Control   = {static_cast<ULONG>(control.size()), control.data()};
		WSACMSGHDR* c     = WSA_CMSG_FIRSTHDR(&message);
		c->cmsg_level     = IPPROTO_UDP;
		c->cmsg_type      = UDP_SEND_MSG_SIZE;
		c->cmsg_len       = WSA_CMSG_LEN(sizeof(DWORD));
		const DWORD piece = static_cast<DWORD>(batch[first].size());
		std::memcpy(WSA_CMSG_DATA(c), &piece, sizeof(piece));
	}
	DWORD bytes = 0;
	m_counts.send_calls++;
	if (WSASendMsg(m_socket, &message, 0, &bytes, nullptr, nullptr) == 0) {
		count        = group;
		m_bad_groups = group > 1 ? 0 : m_bad_groups;
		return Sent::Some;
	}
	code = System::LastCode();
	if (System::WouldWait(code) || code == WSAENOBUFS) {
		return Sent::Full;
	}
	if (group > 1) {
		count = group;
		return Sent::Group;
	}
	return code == WSAEMSGSIZE ? Sent::TooLarge : Sent::Failed;
}

// Windows has no call for several at once.
size_t UdpSocket::Receive(DatagramBatch& batch, Error& error) {
	batch.Clear();
	for (size_t skipped = 0; !batch.Full() && skipped < DatagramBatch::MOST;) { // whoever sends us rubbish must not keep us here
		System::SocketAddress from;
		int                   size = static_cast<int>(from.bytes.size());
		sockaddr*             name = m_connected ? nullptr : reinterpret_cast<sockaddr*>(from.bytes.data());
		m_counts.receive_calls++;
		const int bytes =
		    recvfrom(m_socket, reinterpret_cast<char*>(batch.Next().data()), static_cast<int>(MAX_DATAGRAM), 0, name, m_connected ? nullptr : &size);
		if (bytes >= 0) {
			batch.Add(static_cast<size_t>(bytes), m_connected ? Address {} : System::FromSystem(from));
			continue;
		}
		const int code = System::LastCode();
		if (code == WSAEMSGSIZE || code == WSAECONNRESET || code == WSAENETRESET) { // too large to be ours; the others as when opening
			skipped++;
			continue;
		}
		if (!System::WouldWait(code)) {
			error.Set("receiving failed", code);
		}
		break;
	}
	m_counts.received += batch.Count();
	return batch.Count();
}

} // namespace KytyLink
