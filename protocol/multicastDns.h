#ifndef KYTYLINK_PROTOCOL_MULTICASTDNS_H_
#define KYTYLINK_PROTOCOL_MULTICASTDNS_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// How a host is found: questions and answers of multicast DNS (RFC 6762) with DNS service discovery (RFC 6763), as much of them as one service takes. What
// stands in a packet, without a socket; Announcer and Finder have those.
//
//   _kytylink._tcp.local                    PTR   kytylink-<mark>._kytylink._tcp.local
//   kytylink-<mark>._kytylink._tcp.local    SRV   port, kytylink-<mark>.local
//                                           TXT   v=1  id=<mark>  name=<name of the host>
//   kytylink-<mark>.local                   A, AAAA
//
// The mark is of the host's lasting key (MarkOf), so these names are nobody else's, and the host does not have to ask first whether they are free. It does not
// call itself by the machine's own name, which another program on it may already speak for.
namespace KytyLink {

inline constexpr uint16_t FINDING_PORT    = 5353;
inline constexpr uint8_t  FINDING_VERSION = 1; // Handshake::VERSION: an app sees that it is too old before it knocks
inline constexpr size_t   MOST_DNS_BYTES  = 1472; // more never comes in one piece, and we never say as much
inline constexpr size_t   MOST_DNS_PLACES = 8;    // addresses in one answer

// What a host says about itself, and all that it says.
struct HostSaid {
	std::array<char, 17> mark    = {}; // 16 of 0-9 and a-f, and a zero
	std::array<char, 64> name    = {}; // UTF-8 up to a zero
	uint16_t             port    = 0;  // TCP, of all connections
	uint16_t             version = FINDING_VERSION;
};

// An address as in the packet: 4 bytes or 16.
struct DnsPlace {
	std::array<uint8_t, 16> bytes = {};
	bool                    v6    = false;
};

// "Who has this service?", for an app that listens on a port of its own. Its size.
size_t WriteQuestion(uint16_t id, std::span<uint8_t> out);

// What somebody wants to know of what we have.
struct DnsAsked {
	enum Record : uint8_t { Pointer = 1, Service = 2, Text = 4, Place4 = 8, Place6 = 16, Kinds = 32 }; // Kinds: which services there are at all
	uint8_t                  records = 0; // of Record; 0: nothing that is ours
	uint16_t                 id      = 0;
	std::span<const uint8_t> question;       // the first that is ours, as it was asked
	bool                     whole = true;   // it stands there without a reference to another place in the packet
};
// `mark`: ours. Not asked for is what the asker says that he knows already. Nothing in a packet makes it read outside of it or go round in circles.
DnsAsked ReadQuestion(std::span<const uint8_t> packet, std::span<const char, 17> mark);

enum class DnsTo : uint8_t {
	One, // who asked from a port of his own gets a plain DNS answer: his number and question again, and nothing to keep (6.7)
	All, // the group
	Bye  // the group: this host is gone
};
// Its size, or 0. What was asked for comes first and the rest behind it, so that nobody has to ask twice.
size_t WriteAnswer(DnsTo to, const DnsAsked& asked, const HostSaid& host, std::span<const DnsPlace> places, std::span<uint8_t> out);

// For the app: an answer to the question with this number, of a host that calls itself as it should. The name is plain text, whatever was sent. Where the host
// is, the packet's sender says and not what is in it: so nobody can send an app to somebody else.
bool ReadAnswer(std::span<const uint8_t> packet, uint16_t id, HostSaid& host);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_MULTICASTDNS_H_
