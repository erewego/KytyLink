#ifndef KYTYLINK_SESSION_ANNOUNCER_H_
#define KYTYLINK_SESSION_ANNOUNCER_H_

#include "protocol/multicastDns.h"
#include "session/thread.h"
#include "transport/address.h"
#include "transport/error.h"
#include "transport/groupSocket.h"
#include "transport/keys.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace KytyLink {

struct AnnouncerSettings {
	PublicKey            key;             // HostPairing::Shown
	std::array<char, 64> name       = {}; // what the player calls this machine. Everybody in the network can read it: not the name of a person
	uint16_t             port       = 0;  // of the doors, TCP
	std::array<Address, 2> doors    = {}; // where they are (HostSession::Door), when they are not at all of this machine's addresses: nobody else is told anything. None:
	                                      // at all of them
	uint16_t             group_port = FINDING_PORT;
	bool                 loopback   = false; // only there: for tests
	Address              only       = {};    // no group, but exactly this address: for tests on a machine that lets no program listen
};

// Tells apps in the home network where this host is, when they ask (protocol/multicastDns.h). It needs nothing installed, and works beside a program that does
// the same for the whole machine. One thread, which sleeps while nobody asks; it looks at the networks again every 15 seconds.
//
// It answers only who is in the same network, and no more than 50 in a second, so that nobody can make it shout at a third one. Of these one address gets five,
// so that one who asks without end does not keep it from the others.
//
// Beyond what an app needs it does what others expect who look into the network: it says that it is there and that it goes, answers the group and leaves
// out what is known. Not done: asking whether its names are free (they have a mark that nobody else has), lists of known answers over several packets, and
// saying of what there is none.
class Announcer {
public:
	Announcer() = default;
	~Announcer() { End(); }
	Announcer(const Announcer&)            = delete;
	Announcer& operator=(const Announcer&) = delete;

	// A network that cannot be used now is tried again later, so false is only: no thread, or nothing to say.
	bool Begin(const AnnouncerSettings& settings, Error& error);
	void End(); // a quarter of a second at most

	struct Counts {
		uint32_t asked    = 0; // questions for us
		uint32_t answered = 0;
		uint32_t networks = 0; // where it listens now, IPv4 and IPv6 apart
	};
	[[nodiscard]] Counts All() const { return {m_asked, m_answered, m_networks}; }
	// With `only`: where it listens.
	[[nodiscard]] Address Local() const { return m_local; }

private:
	struct Place {
		Network     network;
		GroupSocket socket;
		uint8_t     records = 0; // that the group is to hear
		uint64_t    due     = 0; // when; NEVER: nothing is to be said
		uint64_t    said    = 0; // when it was the last time
	};

	void Run();
	void Look(uint64_t now_us);
	void Take(Place& place, uint64_t now_us);
	void Answer(Place& place, DnsTo to, const DnsAsked& asked, const Address* one);

	AnnouncerSettings     m_settings;
	HostSaid              m_said;
	GroupSocket           m_only;
	Address               m_local;
	Thread                m_thread;
	std::atomic<bool>     m_over {false};
	std::atomic<uint32_t> m_asked {0}, m_answered {0}, m_networks {0};

	// The thread's.
	std::vector<Place>      m_places;
	std::vector<Network>    m_seen;
	bool                    m_missing     = false; // one could not be opened
	uint64_t                m_second      = 0;     // answers to single ones are counted from here on
	size_t                  m_this_second = 0;
	std::array<Address, 50> m_answered_to; // whom
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_ANNOUNCER_H_
