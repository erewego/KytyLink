#include "transport/system.h"

#include "transport/sleeper.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace KytyLink {

namespace System {

namespace {

// When what was sent is not confirmed for so long, the connection is over. The system's own patience is a quarter of an hour.
constexpr int UNANSWERED_MS = 10000;

#ifdef _WIN32
using Length = int;

bool Start(Error& error) {
	static const int code = [] {
		WSADATA data;
		return WSAStartup(MAKEWORD(2, 2), &data); // for as long as the program runs
	}();
	if (code != 0) {
		error.Set("the network cannot be used", code);
	}
	return code == 0;
}

bool NeverWaits(Socket socket) {
	u_long on = 1;
	return ioctlsocket(socket, FIONBIO, &on) == 0;
}

char* Raw(void* p) {
	return static_cast<char*>(p);
}
const char* Raw(const void* p) {
	return static_cast<const char*>(p);
}
SOCKET Native(Socket s) {
	return s;
}
#else
using Length = socklen_t;

void* Raw(void* p) {
	return p;
}
const void* Raw(const void* p) {
	return p;
}
int Native(Socket s) {
	return static_cast<int>(s);
}
#endif

sockaddr* Raw(SocketAddress& a) {
	return reinterpret_cast<sockaddr*>(a.bytes.data());
}
const sockaddr* Raw(const SocketAddress& a) {
	return reinterpret_cast<const sockaddr*>(a.bytes.data());
}

} // namespace

SocketAddress ToSystem(const Address& address) {
	SocketAddress out;
	static_assert(sizeof(sockaddr_storage) <= sizeof(out.bytes));
	if (address.family == Family::V4) {
		sockaddr_in v4 = {};
		v4.sin_family  = AF_INET;
		v4.sin_port    = htons(address.port);
		std::memcpy(&v4.sin_addr, address.bytes.data(), 4);
		std::memcpy(out.bytes.data(), &v4, out.size = sizeof(v4));
	} else if (address.family == Family::V6) {
		sockaddr_in6 v6  = {};
		v6.sin6_family   = AF_INET6;
		v6.sin6_port     = htons(address.port);
		v6.sin6_scope_id = address.scope;
		std::memcpy(&v6.sin6_addr, address.bytes.data(), 16);
		std::memcpy(out.bytes.data(), &v6, out.size = sizeof(v6));
	}
	return out;
}

Address FromSystem(const SocketAddress& address) {
	Address      out;
	sockaddr_in  v4;
	sockaddr_in6 v6;
	std::memcpy(&v4, address.bytes.data(), sizeof(v4));
	std::memcpy(&v6, address.bytes.data(), sizeof(v6));
	if (v4.sin_family == AF_INET) {
		out.family = Family::V4;
		out.port   = ntohs(v4.sin_port);
		std::memcpy(out.bytes.data(), &v4.sin_addr, 4);
	} else if (v6.sin6_family == AF_INET6) {
		out.family = Family::V6;
		out.port   = ntohs(v6.sin6_port);
		out.scope  = v6.sin6_scope_id;
		std::memcpy(out.bytes.data(), &v6.sin6_addr, 16);
	}
	return out;
}

int LastCode() {
#ifdef _WIN32
	return WSAGetLastError();
#else
	return errno;
#endif
}

bool WouldWait(int code) {
#ifdef _WIN32
	return code == WSAEWOULDBLOCK;
#else
	return code == EAGAIN || code == EWOULDBLOCK || code == EINPROGRESS;
#endif
}

bool IsCut(int code) {
#ifdef _WIN32
	return code == WSAECONNRESET || code == WSAECONNABORTED;
#else
	return code == ECONNRESET || code == ECONNABORTED || code == EPIPE;
#endif
}

const char* Words(int code) {
	switch (code) {
#ifdef _WIN32
#define KYTYLINK_CODE(name) WSA##name
#else
#define KYTYLINK_CODE(name) name
		case EPERM:
		case EPIPE: return code == EPIPE ? "the other end ended it" : "not allowed, by rights or a firewall";
		case ENOMEM: return "the system has no memory for it";
#endif
		case KYTYLINK_CODE(ECONNREFUSED): return "nobody listens there";
		case KYTYLINK_CODE(ECONNRESET):
		case KYTYLINK_CODE(ECONNABORTED): return "the other end ended it";
		case KYTYLINK_CODE(ETIMEDOUT): return "no answer";
		case KYTYLINK_CODE(EADDRINUSE): return "the port is taken";
		case KYTYLINK_CODE(EADDRNOTAVAIL): return "this machine does not have that address";
		case KYTYLINK_CODE(ENETUNREACH):
		case KYTYLINK_CODE(EHOSTUNREACH): return "there is no way to that address";
		case KYTYLINK_CODE(ENETDOWN): return "the network is off";
		case KYTYLINK_CODE(EACCES): return "not allowed, by rights or a firewall";
		case KYTYLINK_CODE(EMSGSIZE): return "a packet is larger than the network carries";
		case KYTYLINK_CODE(EAFNOSUPPORT): return "this machine has no such kind of address";
		case KYTYLINK_CODE(EMFILE): return "this program has too many files and sockets open";
		case KYTYLINK_CODE(ENOBUFS): return "the system has no memory for it";
#undef KYTYLINK_CODE
		default: return nullptr;
	}
}

Socket OpenSocket(bool tcp, Family family, Error& error) {
	const int system_family = family == Family::V6 ? AF_INET6 : AF_INET;
	const int type          = tcp ? SOCK_STREAM : SOCK_DGRAM;
#ifdef _WIN32
	if (!Start(error)) {
		return NO_SOCKET;
	}
	Socket socket = WSASocketW(system_family, type, 0, nullptr, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
	if (socket != NO_SOCKET && !NeverWaits(socket)) {
		CloseSocket(socket);
	}
#else
	const auto socket = static_cast<Socket>(::socket(system_family, type | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
#endif
	if (socket == NO_SOCKET) {
		error.Set("no socket", LastCode());
	} else if (family == Family::V6) {
		SetOption(socket, IPPROTO_IPV6, IPV6_V6ONLY, 1);
	}
#ifdef _WIN32
	SetOption(socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, 1); // else another program can take the port as well
#else
	if (tcp) {
		SetOption(socket, SOL_SOCKET, SO_REUSEADDR, 1); // else the port stays taken for a minute after the last connection
	}
#endif
	return socket;
}

void CloseSocket(Socket& socket) {
	if (socket != NO_SOCKET) {
#ifdef _WIN32
		closesocket(socket);
#else
		close(Native(socket));
#endif
		socket = NO_SOCKET;
	}
}

void CutSocket(Socket& socket) {
	linger at_once   = {};
	at_once.l_onoff  = 1;
	at_once.l_linger = 0;
	setsockopt(Native(socket), SOL_SOCKET, SO_LINGER, Raw(static_cast<const void*>(&at_once)), sizeof(at_once));
	CloseSocket(socket);
}

bool Bind(Socket socket, const Address& local, Error& error) {
	const auto address = ToSystem(local);
	if (bind(Native(socket), Raw(address), static_cast<Length>(address.size)) != 0) {
		error.Set("the port cannot be opened", LastCode());
		return false;
	}
	return true;
}

Address LocalAddress(Socket socket) {
	SocketAddress address;
	auto          size = static_cast<Length>(address.bytes.size());
	return getsockname(Native(socket), Raw(address), &size) == 0 ? FromSystem(address) : Address {};
}

bool SetOption(Socket socket, int level, int name, int value) {
	return setsockopt(Native(socket), level, name, Raw(static_cast<const void*>(&value)), sizeof(value)) == 0;
}

int GetOption(Socket socket, int level, int name) {
	int  value = 0;
	auto size  = static_cast<Length>(sizeof(value));
	return getsockopt(Native(socket), level, name, Raw(static_cast<void*>(&value)), &size) == 0 ? value : -1;
}

int Connect(Socket socket, const Address& to) {
	const auto address = ToSystem(to);
	return connect(Native(socket), Raw(address), static_cast<Length>(address.size)) == 0 ? 0 : LastCode();
}

bool BeginListening(Socket socket) {
	return listen(Native(socket), 64) == 0; // with fewer, someone who calls quickly makes others wait a second for their next try
}

Socket Accept(Socket listening, Address& from) {
	SocketAddress address;
	auto          size = static_cast<Length>(address.bytes.size());
#ifdef _WIN32
	Socket socket = accept(listening, Raw(address), &size);
	if (socket != NO_SOCKET) {
		SetHandleInformation(reinterpret_cast<HANDLE>(socket), HANDLE_FLAG_INHERIT, 0);
		if (!NeverWaits(socket)) {
			CloseSocket(socket);
		}
	}
#else
	const auto socket = static_cast<Socket>(accept4(Native(listening), Raw(address), &size, SOCK_NONBLOCK | SOCK_CLOEXEC));
#endif
	from = FromSystem(address);
	return socket;
}

void SetUpConnection(Socket socket) {
	SetOption(socket, IPPROTO_TCP, TCP_NODELAY, 1);
#ifdef _WIN32
	SetOption(socket, IPPROTO_TCP, TCP_MAXRT, UNANSWERED_MS / 1000);
#else
	SetOption(socket, IPPROTO_TCP, TCP_USER_TIMEOUT, UNANSWERED_MS);
#endif
}

namespace {

bool Poll(std::span<pollfd> all, uint64_t until_us) {
	for (;;) {
		const uint64_t now     = NowUs();
		const uint64_t left_ms = until_us > now ? std::min<uint64_t>((until_us - now - 1) / 1000 + 1, 1000000) : 0;
#ifdef _WIN32
		const int ready = WSAPoll(all.data(), static_cast<ULONG>(all.size()), static_cast<int>(left_ms));
#else
		const int ready = poll(all.data(), all.size(), static_cast<int>(left_ms));
		if (ready < 0 && errno == EINTR) {
			continue;
		}
#endif
		if (ready != 0 || NowUs() >= until_us) {
			return ready != 0; // also with an error, which the next call will tell
		}
	}
}

} // namespace

bool WaitFor(Socket socket, bool to_send, uint64_t until_us) {
	pollfd one = {};
	one.fd     = Native(socket);
	one.events = static_cast<short>(to_send ? POLLOUT : POLLIN);
	return Poll(std::span(&one, 1), until_us);
}

bool WaitForAny(std::span<const Socket> sockets, std::span<bool> ready, uint64_t until_us) {
	std::array<pollfd, 32> all   = {};
	const size_t           count = std::min({sockets.size(), ready.size(), all.size()});
	for (size_t i = 0; i < count; i++) {
		all[i].fd     = Native(sockets[i]);
		all[i].events = POLLIN;
	}
	const bool some = Poll(std::span(all).first(count), until_us);
	for (size_t i = 0; i < count; i++) {
		ready[i] = some && all[i].revents != 0;
	}
	return some;
}

int PendingCode(Socket socket) {
	return std::max(GetOption(socket, SOL_SOCKET, SO_ERROR), 0);
}

void LimitUnsent(Socket socket, uint32_t bytes) {
	SetOption(socket, SOL_SOCKET, SO_SNDBUF, static_cast<int>(bytes));
}

void EndConnection(Socket socket) {
#ifdef _WIN32
	shutdown(socket, SD_BOTH);
#else
	shutdown(Native(socket), SHUT_RDWR);
#endif
}

#ifdef __linux__
Socket TakeConnection(int descriptor) {
	auto       socket = descriptor < 0 ? NO_SOCKET : static_cast<Socket>(descriptor);
	const int  domain = GetOption(socket, SOL_SOCKET, SO_DOMAIN);
	const bool ours   = (domain == AF_INET || domain == AF_INET6) && GetOption(socket, SOL_SOCKET, SO_PROTOCOL) == IPPROTO_TCP && GetOption(socket, SOL_SOCKET, SO_ACCEPTCONN) == 0;
	if (!ours || fcntl(descriptor, F_SETFD, FD_CLOEXEC) != 0 || fcntl(descriptor, F_SETFL, O_NONBLOCK) != 0) {
		CloseSocket(socket);
	}
	return socket;
}

int DescriptorOf(Socket socket) {
	return socket == NO_SOCKET ? -1 : Native(socket);
}
#else
Socket TakeConnection(int /*descriptor*/) {
	return NO_SOCKET;
}

int DescriptorOf(Socket /*socket*/) {
	return -1;
}
#endif

ptrdiff_t Send(Socket socket, std::span<const uint8_t> bytes) {
#ifdef _WIN32
	return send(socket, reinterpret_cast<const char*>(bytes.data()), static_cast<int>(bytes.size()), 0);
#else
	return send(Native(socket), bytes.data(), bytes.size(), MSG_NOSIGNAL);
#endif
}

ptrdiff_t Receive(Socket socket, std::span<uint8_t> into) {
#ifdef _WIN32
	return recv(socket, reinterpret_cast<char*>(into.data()), static_cast<int>(into.size()), 0);
#else
	return recv(Native(socket), into.data(), into.size(), 0);
#endif
}

} // namespace System

void Error::Set(const char* what, int system_code) {
	const char* why = System::Words(system_code);
	if (system_code == 0) {
		std::snprintf(m_text.data(), m_text.size(), "%s", what);
	} else if (why != nullptr) {
		std::snprintf(m_text.data(), m_text.size(), "%s: %s", what, why);
	} else {
		std::snprintf(m_text.data(), m_text.size(), "%s: the system says %d", what, system_code);
	}
}

Address Address::Loopback(Family family, uint16_t port) {
	Address address;
	address.family = family;
	address.port   = port;
	if (family == Family::V4) {
		address.bytes = {127, 0, 0, 1};
	} else {
		address.bytes[15] = 1;
	}
	return address;
}

bool ReadAddress(const char* text, Address& address) {
	address                       = {};
	const bool           brackets = text[0] == '[';
	const char*          host     = text + (brackets ? 1 : 0);
	const char*          host_end = std::strchr(host, brackets ? ']' : ':');
	std::array<char, 72> name     = {};
	if (host_end == nullptr || host_end == host || static_cast<size_t>(host_end - host) >= name.size()) {
		return false;
	}
	std::memcpy(name.data(), host, static_cast<size_t>(host_end - host));
	const char* port = host_end + (brackets ? 1 : 0);
	if (*port != ':' || std::strchr(port + 1, ':') != nullptr) { // the second: a V6 address without brackets
		return false;
	}
	uint32_t number = 0;
	size_t   digits = 0;
	for (port++; *port >= '0' && *port <= '9' && digits < 5; port++, digits++) {
		number = number * 10 + static_cast<uint32_t>(*port - '0');
	}
	if (digits == 0 || *port != '\0' || number > UINT16_MAX) {
		return false;
	}
	// The scope behind a V6 address: "%2", or on Linux also "%eth0".
	uint32_t scope = 0;
	if (char* mark = std::strchr(name.data(), '%'); brackets && mark != nullptr) {
		*mark++ = '\0';
		size_t i = 0;
		for (; mark[i] >= '0' && mark[i] <= '9' && i < 9; i++) {
			scope = scope * 10 + static_cast<uint32_t>(mark[i] - '0');
		}
#ifndef _WIN32
		if (mark[i] != '\0') {
			scope = if_nametoindex(mark);
			i     = std::strlen(mark);
		}
#endif
		if (scope == 0 || mark[i] != '\0') {
			return false;
		}
	}
	std::array<uint8_t, 16> bytes = {};
	// This one takes whole addresses only: for others of the system "1" is one, and "127.1".
	if (inet_pton(brackets ? AF_INET6 : AF_INET, name.data(), bytes.data()) != 1) {
		return false;
	}
	address = {brackets ? Family::V6 : Family::V4, static_cast<uint16_t>(number), scope, bytes};
	return true;
}

std::array<char, 80> AddressText(const Address& address) {
	std::array<char, 80> text  = {};
	std::array<char, 56> name  = {};
	std::array<char, 16> scope = {};
	const bool           v6    = address.family == Family::V6;
	if (address.family == Family::None || inet_ntop(v6 ? AF_INET6 : AF_INET, address.bytes.data(), name.data(), name.size()) == nullptr) {
		std::snprintf(text.data(), text.size(), "no address");
		return text;
	}
	if (v6 && address.scope != 0) {
		std::snprintf(scope.data(), scope.size(), "%%%u", static_cast<unsigned>(address.scope));
	}
	std::snprintf(text.data(), text.size(), v6 ? "[%s%s]:%u" : "%s%s:%u", name.data(), scope.data(), static_cast<unsigned>(address.port));
	return text;
}

std::array<char, 80> ShortAddressText(const Address& address) {
	auto text = AddressText(address);
	if (address.family == Family::None || address.port != DEFAULT_PORT) {
		return text;
	}
	const bool           v6    = text[0] == '[';
	const size_t         until = std::string_view(text.data()).rfind(v6 ? ']' : ':');
	std::array<char, 80> shorter = {};
	std::copy(text.begin() + (v6 ? 1 : 0), text.begin() + static_cast<std::ptrdiff_t>(until), shorter.begin());
	return shorter;
}

} // namespace KytyLink
