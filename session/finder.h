#ifndef KYTYLINK_SESSION_FINDER_H_
#define KYTYLINK_SESSION_FINDER_H_

#include "protocol/multicastDns.h"
#include "session/thread.h"
#include "transport/address.h"
#include "transport/codeExchange.h"
#include "transport/error.h"
#include "transport/groupSocket.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <utility>
#include <vector>

namespace KytyLink {

struct FinderSettings {
	uint16_t group_port = FINDING_PORT;
	bool     loopback   = false; // only there: for tests
	Address  only       = {};    // no group, but exactly this address: for tests
};

// A host that has answered lately. Nothing of it is proved: it is for showing, and for a try to connect, in which the host has to prove its key.
struct FoundHost {
	HostMark             mark    = {};
	std::array<char, 64> name    = {}; // plain UTF-8
	Address              at      = {}; // where the answer came from, with the port that it said
	uint16_t             version = 0;  // Handshake::VERSION, or it is of another build
};

// The app's end of finding (protocol/multicastDns.h). It asks in each network of this machine from a port of its own, and the answers come straight back to
// that: so it is in no group, which Android allows only with a right of its own, and a firewall that lets answers to a question in lets these in. (One on Linux
// that counts connections does not: the question went to a group and the answer comes from a machine. An address that is typed is for that.)
//
// It asks after 2, 4, 8 ... and in the end every 30 seconds; when one that was there does not answer, again after 2. Who misses three in a row is gone. Between
// two questions it has no socket open.
//
// Of each address it takes four hosts at most that the app does not know, so that one machine cannot fill the list. Rubbish it reads and forgets.
class Finder {
public:
	Finder() = default;
	~Finder() { End(); }
	Finder(const Finder&)            = delete;
	Finder& operator=(const Finder&) = delete;

	bool Begin(const FinderSettings& settings, Error& error);
	void End(); // a tenth of a second at most

	// Any thread.

	// The hosts that the app knows, and where they were last: these always have room, whatever strangers answer, and one that answers from there counts before
	// another one that says the same mark.
	using Known = std::vector<std::pair<HostMark, Address>>;
	void                                 Know(Known known);
	void                                 AskNow(); // from the beginning
	void                                 Rest(bool rests); // asks nothing any more, and keeps what it has; afterwards from the beginning
	[[nodiscard]] std::vector<FoundHost> Found() const;
	// In the first seconds, when it is not to be said yet that there is none.
	[[nodiscard]] bool Searching() const { return m_searching; }

private:
	static constexpr size_t MOST_HOSTS   = 32;
	static constexpr int    MOST_FOR_ONE = 4; // address

	struct Seen {
		FoundHost host;
		uint32_t  answered = 0; // the last round in which it did
		uint32_t  from_at  = 0; // and that in which it did from host.at
	};

	void Run();
	void Round();
	void Take(const HostSaid& said, const Address& from);
	bool Count();

	FinderSettings          m_settings;
	Thread                  m_thread;
	mutable std::mutex      m_mutex; // for these
	std::condition_variable m_changed;
	std::atomic<bool>       m_over {false};
	std::atomic<bool>       m_searching {false};
	bool                    m_anew  = false;
	bool                    m_rests = false;
	uint32_t                m_round = 0;
	std::vector<Seen>       m_seen;
	Known                   m_known;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_FINDER_H_
