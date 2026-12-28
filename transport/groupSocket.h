#ifndef KYTYLINK_TRANSPORT_GROUPSOCKET_H_
#define KYTYLINK_TRANSPORT_GROUPSOCKET_H_

#include "transport/address.h"
#include "transport/error.h"
#include "transport/system.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace KytyLink {

// One of this machine's networks: a card, or what stands for one.
struct Network {
	struct Own {
		Address address;  // without a port
		uint8_t bits = 0; // so many of its first are the same for all in this network
	};
	uint32_t         index    = 0; // the system's number
	bool             loopback = false;
	std::vector<Own> own;

	[[nodiscard]] bool Has(Family family) const;
	// Whether somebody with this address is in it, and not behind a router.
	[[nodiscard]] bool IsIn(const Address& address) const;
	bool               operator==(const Network& other) const;
};
// Those that are up and can reach a group; or, for tests, only the loopback, which reaches nobody.
std::vector<Network> Networks(bool only_loopback);

// A datagram socket on one network for small packets to a group and from it: how machines find each other (protocol/multicastDns.h). It never waits.
class GroupSocket {
public:
	GroupSocket() = default;
	~GroupSocket() { Close(); }
	GroupSocket(GroupSocket&& other) noexcept: m_socket(std::exchange(other.m_socket, System::NO_SOCKET)), m_group(other.m_group) {}
	GroupSocket& operator=(GroupSocket&& other) noexcept {
		std::swap(m_socket, other.m_socket);
		std::swap(m_group, other.m_group);
		return *this;
	}

	// The group of multicast DNS.
	static Address FindingGroup(Family family, uint16_t port);

	// For who asks: a port of its own, on which only those answer that were asked. It is in no group, so it needs no right for that.
	bool OpenToAsk(const Network& network, const Address& group, Error& error);
	// For who answers: the group's port, beside others on this machine that have it too. What is sent to this machine alone on that port stays theirs (on Windows
	// the system decides who gets it).
	bool OpenToAnswer(const Network& network, const Address& group, Error& error);
	// Without a group: at exactly this address. For tests on a machine where no program may listen to the network.
	bool OpenAt(const Address& local, Error& error);
	void Close() { System::CloseSocket(m_socket); }

	bool SendToGroup(std::span<const uint8_t> packet) { return SendTo(packet, m_group); }
	bool SendTo(std::span<const uint8_t> packet, const Address& to);
	// 0: nothing is there. One that is longer than `into` counts as none and is gone.
	size_t Receive(std::span<uint8_t> into, Address& from);

	[[nodiscard]] bool           IsOpen() const { return m_socket != System::NO_SOCKET; }
	[[nodiscard]] Address        Local() const { return System::LocalAddress(m_socket); }
	[[nodiscard]] System::Socket Raw() const { return m_socket; }

private:
	bool Join(const Network& network);
	bool SendsOn(const Network& network);

	System::Socket m_socket = System::NO_SOCKET;
	Address        m_group;
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_GROUPSOCKET_H_
