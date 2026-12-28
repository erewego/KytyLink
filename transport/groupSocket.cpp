#include "transport/groupSocket.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <cerrno>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

#include <algorithm>
#include <cstring>

namespace KytyLink {

namespace {

constexpr int HOPS = 255; // RFC 6762, 11: so that one who looks sees that nobody has passed it on

#ifndef _WIN32
#ifndef IP_MULTICAST_ALL
constexpr int IP_MULTICAST_ALL = 49;
#endif
#endif

Network& NetworkOf(std::vector<Network>& all, uint32_t index, bool loopback) {
	const auto at = std::find_if(all.begin(), all.end(), [&](const Network& n) { return n.index == index; });
	return at != all.end() ? *at : all.emplace_back(Network {.index = index, .loopback = loopback, .own = {}});
}

bool IsLinkLocal(const Address& a) {
	return a.family == Family::V6 && a.bytes[0] == 0xfe && (a.bytes[1] & 0xc0u) == 0x80;
}

void AddOwn(Network& network, Address address, unsigned bits) {
	address.port  = 0;
	address.scope = IsLinkLocal(address) ? network.index : 0;
	if (address.family != Family::None) {
		network.own.push_back({address, static_cast<uint8_t>(std::min(bits, address.family == Family::V4 ? 32u : 128u))});
	}
}

} // namespace

bool Network::Has(Family family) const {
	return std::any_of(own.begin(), own.end(), [&](const Own& o) { return o.address.family == family; });
}

bool Network::IsIn(const Address& address) const {
	if (IsLinkLocal(address) && address.scope != index) {
		return false;
	}
	return std::any_of(own.begin(), own.end(), [&](const Own& o) {
		if (o.address.family != address.family) {
			return false;
		}
		for (unsigned i = 0; i < o.bits; i++) {
			if (((o.address.bytes[i / 8] ^ address.bytes[i / 8]) >> (7 - i % 8) & 1) != 0) {
				return false;
			}
		}
		return true;
	});
}

bool Network::operator==(const Network& other) const {
	return index == other.index && std::equal(own.begin(), own.end(), other.own.begin(), other.own.end(),
	                                          [](const Own& a, const Own& b) { return a.address == b.address && a.bits == b.bits; });
}

#ifdef _WIN32

std::vector<Network> Networks(bool only_loopback) {
	std::vector<Network> all;
	std::vector<uint8_t> room(16384);
	ULONG                size = static_cast<ULONG>(room.size());
	const ULONG          what = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME;
	ULONG                code = 0;
	for (int i = 0; i < 4; i++) { // it may become more between two calls
		code = GetAdaptersAddresses(AF_UNSPEC, what, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(room.data()), &size);
		if (code != ERROR_BUFFER_OVERFLOW) {
			break;
		}
		room.resize(size);
	}
	if (code != NO_ERROR) {
		return all;
	}
	for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(room.data()); a != nullptr; a = a->Next) {
		const bool is_loopback = a->IfType == IF_TYPE_SOFTWARE_LOOPBACK;
		if (a->OperStatus != IfOperStatusUp || (a->Flags & IP_ADAPTER_NO_MULTICAST) != 0 || is_loopback != only_loopback) {
			continue;
		}
		for (auto* u = a->FirstUnicastAddress; u != nullptr; u = u->Next) {
			System::SocketAddress raw;
			const auto            bytes = static_cast<size_t>(u->Address.iSockaddrLength);
			std::memcpy(raw.bytes.data(), u->Address.lpSockaddr, std::min(bytes, raw.bytes.size()));
			const Address address = System::FromSystem(raw);
			AddOwn(NetworkOf(all, address.family == Family::V6 ? a->Ipv6IfIndex : a->IfIndex, is_loopback), address, u->OnLinkPrefixLength);
		}
	}
	return all;
}

#else

std::vector<Network> Networks(bool only_loopback) {
	std::vector<Network> all;
	ifaddrs*             first = nullptr;
	if (getifaddrs(&first) != 0) {
		return all;
	}
	for (const ifaddrs* a = first; a != nullptr; a = a->ifa_next) {
		const bool is_loopback = (a->ifa_flags & IFF_LOOPBACK) != 0;
		const bool reaches     = is_loopback || (a->ifa_flags & IFF_MULTICAST) != 0;
		if (a->ifa_addr == nullptr || a->ifa_netmask == nullptr || (a->ifa_flags & IFF_UP) == 0 || (a->ifa_flags & IFF_RUNNING) == 0 || !reaches ||
		    is_loopback != only_loopback) {
			continue;
		}
		const int family = a->ifa_addr->sa_family;
		if (family != AF_INET && family != AF_INET6) {
			continue;
		}
		System::SocketAddress raw, mask;
		const size_t          size = family == AF_INET ? sizeof(sockaddr_in) : sizeof(sockaddr_in6);
		std::memcpy(raw.bytes.data(), a->ifa_addr, size);
		std::memcpy(mask.bytes.data(), a->ifa_netmask, size);
		mask.bytes[0]       = raw.bytes[0]; // (some systems leave the family out there)
		mask.bytes[1]       = raw.bytes[1];
		unsigned   bits     = 0;
		const auto the_mask = System::FromSystem(mask);
		while (bits < 128 && (the_mask.bytes[bits / 8] >> (7 - bits % 8) & 1) != 0) {
			bits++;
		}
		AddOwn(NetworkOf(all, if_nametoindex(a->ifa_name), is_loopback), System::FromSystem(raw), bits);
	}
	freeifaddrs(first);
	return all;
}

#endif

Address GroupSocket::FindingGroup(Family family, uint16_t port) {
	Address group {.family = family, .port = port};
	if (family == Family::V4) {
		group.bytes = {224, 0, 0, 251};
	} else {
		group.bytes        = {0xff, 0x02};
		group.bytes.back() = 0xfb;
	}
	return group;
}

bool GroupSocket::SendsOn(const Network& network) {
	if (m_group.family == Family::V6) {
		return System::SetOption(m_socket, IPPROTO_IPV6, IPV6_MULTICAST_IF, static_cast<int>(network.index)) &&
		       System::SetOption(m_socket, IPPROTO_IPV6, IPV6_MULTICAST_HOPS, HOPS) && System::SetOption(m_socket, IPPROTO_IPV6, IPV6_UNICAST_HOPS, HOPS);
	}
#ifdef _WIN32
	const DWORD index = htonl(network.index); // 0.x.x.x is a number and not an address
	const bool  ok    = setsockopt(m_socket, IPPROTO_IP, IP_MULTICAST_IF, reinterpret_cast<const char*>(&index), sizeof(index)) == 0;
#else
	// With an address that it is to come from: for the loopback the system would take that of another network.
	const auto own  = std::find_if(network.own.begin(), network.own.end(), [](const Network::Own& o) { return o.address.family == Family::V4; });
	ip_mreqn   how  = {};
	how.imr_ifindex = static_cast<int>(network.index);
	if (own != network.own.end()) {
		std::memcpy(&how.imr_address, own->address.bytes.data(), 4);
	}
	const bool ok   = setsockopt(static_cast<int>(m_socket), IPPROTO_IP, IP_MULTICAST_IF, &how, sizeof(how)) == 0;
#endif
	return ok && System::SetOption(m_socket, IPPROTO_IP, IP_MULTICAST_TTL, HOPS) && System::SetOption(m_socket, IPPROTO_IP, IP_TTL, HOPS);
}

bool GroupSocket::Join(const Network& network) {
	if (m_group.family == Family::V6) {
		ipv6_mreq how = {};
		std::memcpy(&how.ipv6mr_multiaddr, m_group.bytes.data(), 16);
		how.ipv6mr_interface = network.index;
#ifdef _WIN32
		return setsockopt(m_socket, IPPROTO_IPV6, IPV6_ADD_MEMBERSHIP, reinterpret_cast<const char*>(&how), sizeof(how)) == 0;
#else
		return setsockopt(static_cast<int>(m_socket), IPPROTO_IPV6, IPV6_JOIN_GROUP, &how, sizeof(how)) == 0;
#endif
	}
#ifdef _WIN32
	ip_mreq how = {};
	std::memcpy(&how.imr_multiaddr, m_group.bytes.data(), 4);
	how.imr_interface.s_addr = htonl(network.index);
	return setsockopt(m_socket, IPPROTO_IP, IP_ADD_MEMBERSHIP, reinterpret_cast<const char*>(&how), sizeof(how)) == 0;
#else
	ip_mreqn how = {};
	std::memcpy(&how.imr_multiaddr, m_group.bytes.data(), 4);
	how.imr_ifindex = static_cast<int>(network.index);
	System::SetOption(m_socket, IPPROTO_IP, IP_MULTICAST_ALL, 0); // else it gets what others on this machine have joined for, from their networks
	return setsockopt(static_cast<int>(m_socket), IPPROTO_IP, IP_ADD_MEMBERSHIP, &how, sizeof(how)) == 0;
#endif
}

bool GroupSocket::OpenToAsk(const Network& network, const Address& group, Error& error) {
	Close();
	m_group       = group;
	m_group.scope = group.family == Family::V6 ? network.index : 0;
	m_socket      = System::OpenSocket(false, group.family, error);
	if (!IsOpen()) {
		return false;
	}
	if (!SendsOn(network)) {
		error.Set("nothing can be asked in this network", System::LastCode());
		Close();
		return false;
	}
	if (!System::Bind(m_socket, {.family = group.family}, error)) {
		Close();
		return false;
	}
	return true;
}

bool GroupSocket::OpenToAnswer(const Network& network, const Address& group, Error& error) {
	Close();
	m_group       = group;
	m_group.scope = group.family == Family::V6 ? network.index : 0;
	m_socket      = System::OpenSocket(false, group.family, error);
	if (!IsOpen()) {
		return false;
	}
#ifdef _WIN32
	System::SetOption(m_socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, 0);
	const Address at {.family = group.family, .port = group.port}; // Windows has no port of a group
#else
	const Address at = m_group; // only what is sent to the group: the rest is for whoever else has this port here
#endif
	if (!System::SetOption(m_socket, SOL_SOCKET, SO_REUSEADDR, 1) || !System::Bind(m_socket, at, error)) {
		error.Set("the port for finding cannot be shared", System::LastCode());
		Close();
		return false;
	}
	if (!SendsOn(network) || !Join(network)) {
		error.Set("nobody can be heard in this network", System::LastCode());
		Close();
		return false;
	}
	return true;
}

bool GroupSocket::OpenAt(const Address& local, Error& error) {
	Close();
	m_group  = {};
	m_socket = System::OpenSocket(false, local.family, error);
	if (!IsOpen() || !System::Bind(m_socket, local, error)) {
		Close();
		return false;
	}
	return true;
}

bool GroupSocket::SendTo(std::span<const uint8_t> packet, const Address& to) {
	const auto address = System::ToSystem(to);
	if (!IsOpen() || address.size == 0) {
		return false;
	}
#ifdef _WIN32
	const auto sent = sendto(m_socket, reinterpret_cast<const char*>(packet.data()), static_cast<int>(packet.size()), 0,
	                         reinterpret_cast<const sockaddr*>(address.bytes.data()), address.size);
#else
	const auto sent = sendto(static_cast<int>(m_socket), packet.data(), packet.size(), MSG_NOSIGNAL, reinterpret_cast<const sockaddr*>(address.bytes.data()),
	                         static_cast<socklen_t>(address.size));
#endif
	return sent >= 0 && static_cast<size_t>(sent) == packet.size();
}

size_t GroupSocket::Receive(std::span<uint8_t> into, Address& from) {
	for (int i = 0; i < 16 && IsOpen(); i++) { // what an earlier packet came to is told here too, and says nothing about the next
		System::SocketAddress address;
#ifdef _WIN32
		int        size  = static_cast<int>(address.bytes.size());
		const int  got   = recvfrom(m_socket, reinterpret_cast<char*>(into.data()), static_cast<int>(into.size()), 0, reinterpret_cast<sockaddr*>(address.bytes.data()), &size);
		const bool whole = got > 0; // a longer one is an error here
#else
		socklen_t     size  = static_cast<socklen_t>(address.bytes.size());
		const ssize_t got   = recvfrom(static_cast<int>(m_socket), into.data(), into.size(), MSG_TRUNC, reinterpret_cast<sockaddr*>(address.bytes.data()), &size);
		const bool    whole = got > 0 && static_cast<size_t>(got) <= into.size();
#endif
		if (whole) {
			from = System::FromSystem(address);
			return static_cast<size_t>(got);
		}
		if (got < 0 && System::WouldWait(System::LastCode())) {
			break;
		}
	}
	return 0;
}

} // namespace KytyLink
