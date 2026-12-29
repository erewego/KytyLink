#ifndef KYTYLINK_TRANSPORT_HANDOVER_H_
#define KYTYLINK_TRANSPORT_HANDOVER_H_

#include "protocol/control.h"
#include "transport/address.h"
#include "transport/controlWay.h"
#include "transport/error.h"
#include "transport/tcpSocket.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace KytyLink {

// A connection that stands goes from one process to another on the same machine: the service has the door, and an app that wants to see the title belongs to the title. The app
// notices nothing. What goes over is the socket itself and all that ControlWay knows of it (docs/SERVICE.md, "Handed on"), in one packet over a socket of this user's (AF_UNIX, SOCK_SEQPACKET).
//
// There are keys in it, and each is good for one sender: whoever gives it away has none any more, whether the other one has taken it or not. So it cannot be tried twice. If
// it fails the app's connection is cut, and the app tries again.
//
// Linux only. Elsewhere Give and Take fail and say so.
class HandOver {
public:
	static constexpr uint16_t LAYOUT     = 1;    // Attach::handed: what this build writes, and the newest that it reads
	static constexpr size_t   MOST_BEGUN = 1024; // of a record of which not all has come yet
	static constexpr size_t   MOST_BYTES = 6144; // of the packet: a greeting may be as large as any message, so it is the one message that can be larger than MAX_CONTROL

	// What the service has learned of the app before it gave it away.
	struct Caller {
		Address                          from;
		std::array<char, 64>             name     = {}; // from the list of devices; empty: it came in by a secret
		std::array<uint8_t, MAX_CONTROL> greeting = {}; // its first message, whole
		size_t                           size     = 0;
		uint32_t                         number   = 0; // of this handing on, from 1: the title says it back (Taken)
	};

	// Host only, after the first message and before anything was answered. Takes `way` in any case. False: it is lost. Never waits: a title that takes nothing is as good as none.
	// `kept`: a second descriptor of the connection. After Taken it is closed, which the connection does not notice; if that does not come the connection is ended by it, for the title as well.
	static bool Give(int to, uint16_t layout, ControlWay& way, const Caller& caller, TcpSocket& kept, Error& error);

	// Whether a packet is one for Take: whole, and of this kind.
	static bool IsHanded(std::span<const uint8_t> packet);
	// `packet`: received together with `socket`, which this takes in any case. `way` is as the door would have given it. False: another layout, or something in it that cannot be.
	// The packet's keys are wiped.
	static bool Take(std::span<uint8_t> packet, int socket, ControlWay& way, Caller& caller, Error& error);
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_HANDOVER_H_
