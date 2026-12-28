#ifndef KYTYLINK_SESSION_APPPAIRING_H_
#define KYTYLINK_SESSION_APPPAIRING_H_

#include "app/ui/data.h"
#include "protocol/pairing.h"
#include "session/thread.h"
#include "transport/address.h"
#include "transport/codeExchange.h"
#include "transport/devices.h"
#include "transport/handshake.h"
#include "transport/tcpSocket.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <vector>

namespace KytyLink {

// How it stands with pairing, in the pages' own words (app/ui/data.h).
struct AppPairingStatus {
	PairingStep step        = PairingStep::None;
	uint32_t    wrong_codes = 0;             // since Ask
	bool        code_shown  = false;         // there is one on the host's screen for this device
	uint32_t    wait_s      = 0;             // with Wait and TooManyTries: as the host has said it. Then it is asked again
	Problem     problem     = Problem::None; // nothing comes of it, and it is over
	const char* note        = "";            // more about that
	bool        paired      = false;         // it is over, the good way: the host has this device on its list, and is
	PublicKey   host        = {};            // this one
	PairingName name        = {};
	Address     at          = {};
};

// The app's end of pairing with one host at a time. Its thread is there only meanwhile. After a wrong code it asks for the next one by itself, so the player
// types what he then sees. After as many as a host allows it is over, but for one time that the host locks this device: a host would have. Else it may be somebody in
// between, who gets one guess at the code with each that is typed here, and shows the player the same one each time. When the player asks anew it counts anew: a host that
// was started again meanwhile does not know of the codes before.
class AppPairing {
public:
	explicit AppPairing(const char* name); // of this device, for the host's screen and list; UTF-8
	~AppPairing();                         // as Stop, and waits for the thread: some two seconds at most
	AppPairing(const AppPairing&)            = delete;
	AppPairing& operator=(const AppPairing&) = delete;

	// The window's thread, and no other. None of these waits.
	void             Ask(const Address& to, const DeviceKey& own);
	void             Send(std::span<const char> code); // what is not six digits is a wrong code
	void             Stop();                           // the host takes its code away
	AppPairingStatus Status();
	// Tells a host that this device has unpaired it, so that it takes this device off its list too. It is said before the next Ask: else the host could take it
	// for a word about the new pairing. Nobody hears how it went: a host that is not there keeps the device on its list, and it can be removed there.
	void SayUnpaired(const Address& to, const DeviceKey& own, const PublicKey& host);

private:
	struct Target {
		uint32_t  number = 0;
		Address   to;
		PublicKey own;
	};
	struct Goodbye {
		Address      to;
		Introduction by;
	};
	enum class End : uint8_t { Over, AskAgain };
	static constexpr size_t MOST_GOODBYES = 8;

	bool               Start();
	void               Run();
	void               Say(const Goodbye& goodbye);
	End                Try(const Target& target);
	End                Swap(const Target& target, TcpSocket& connection, CodeExchange& exchange, const PairingName& host, uint64_t until_us);
	bool               Hear(const Target& target, TcpSocket& connection, uint64_t until_us, PairingMessage& message);
	bool               Take(const Target& target, Code& code, uint64_t until_us);
	End                Fail(const Target& target, Problem problem, const char* note = "");
	End                WrongCode(const Target& target, uint32_t shut_s);
	End                Wait(const Target& target, PairingStep step, uint32_t seconds);
	[[nodiscard]] bool Is(const Target& target) const { return m_number == target.number; }
	template <typename Change>
	bool Tell(const Target& target, Change change); // false: the window wants something else by now

	const PairingName       m_name;
	Thread                  m_thread;
	std::atomic<uint32_t>   m_number {0}; // of the newest wish
	std::mutex              m_mutex;      // for these
	std::condition_variable m_changed;
	bool                    m_running = false;
	bool                    m_wanted  = false;
	bool                    m_over    = false;
	Target                  m_target;
	std::vector<Goodbye>    m_goodbyes;
	AppPairingStatus        m_status;
	bool                    m_typed = false; // m_code is what the player typed
	Code                    m_code;

	// The thread's.
	std::array<uint8_t, MOST_PAIRING_BYTES>  m_in    = {};
	std::array<uint8_t, PAIRING_SHOWN_BYTES> m_last  = {}; // the last message as it came
	uint32_t                                 m_tries = 0; // codes that the other end could test, since Ask
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_APPPAIRING_H_
