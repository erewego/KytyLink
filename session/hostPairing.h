#ifndef KYTYLINK_SESSION_HOSTPAIRING_H_
#define KYTYLINK_SESSION_HOSTPAIRING_H_

#include "protocol/pairing.h"
#include "session/pairingLimits.h"
#include "transport/address.h"
#include "transport/codeExchange.h"
#include "transport/devices.h"
#include "transport/door.h"
#include "transport/error.h"
#include "transport/handshake.h"
#include "transport/tcpSocket.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <vector>

namespace KytyLink {

// Why a code goes from the screen.
enum class CodeGone : uint8_t {
	Paired,
	Wrong,      // another one was typed, or the device went away in the middle of it
	TooLate,    // nobody typed it in time
	TurnedAway, // HostPairing::TurnAway
	Left,       // the device does not want it any more, or is gone
	NotSaved,   // the right code, but the list of devices could not be written: a full disk. Nothing has changed, and the device is not paired
	Closed      // Allow(false), or the end, or nobody may ask any more (HostPairing::IsShut)
};

// What the player sees of it. Called by the thread that has the door, which waits meanwhile; no lock is held, so all calls of HostPairing may be made.
class PairingScreen {
public:
	virtual ~PairingScreen() = default;

	// `code`: six digits. `device`: what it calls itself, as StrangersName leaves it, perhaps empty. It proves nothing: a stranger can call himself anything, also
	// "The code is ...". So the code belongs into a place and a size of its own, with nothing of the name beside it or in its look.
	virtual void ShowCode(const char* code, const char* device, uint32_t seconds) = 0;
	// Once for each ShowCode.
	virtual void TakeAway(CodeGone why) = 0;
	// After that. It is stored.
	virtual void Paired(const KnownDevice& device) = 0;
	// The player has unpaired this host at the device, and it is off the list here as well.
	virtual void Unpaired(const KnownDevice& device) = 0;
	// So many wrong codes have come since the last right one: said when that is another number, and of a wrong one before the device hears that it was wrong. A program keeps it on the disk,
	// for HostPairing::GoOnFrom: else whoever guesses begins anew when it does.
	virtual void WrongCodes(uint32_t /*in_a_row*/) {}
	// There were so many, without a right one among them, that no new device may ask any more (PairingLimits::TOO_MANY_WRONG), until HostPairing::AllowAgain.
	virtual void Shut() {}
};

// One line of the list of devices.
struct PairedDevice: KnownDevice {
	bool connected = false; // now. Otherwise `seen_s` says when it was last (calendar.h)
};

struct PairingFiles {
	std::filesystem::path key;     // this host's lasting key; made when it is not there
	std::filesystem::path devices; // who is paired
};

// The host's end of pairing, and the list of those that are paired. HostSession gets it in its settings and then lets in by lasting keys as well; it, or
// whoever else has a Door, calls the lower half. It has no thread of its own.
//
// The rules for strangers are in PairingLimits; docs/SECURITY.md says what the whole is good for.
class HostPairing {
public:
	HostPairing()                              = default;
	HostPairing(const HostPairing&)            = delete;
	HostPairing& operator=(const HostPairing&) = delete;

	// Before anything else, and once. `name`: of this host, for the apps. False: one of the files is there and of no use, and nothing is changed about it.
	bool Begin(const PairingFiles& files, const char* name, PairingScreen& screen, Error& error);

	// After Begin, and before anybody has the door: the number of wrong codes in a row that PairingScreen::WrongCodes was told last, 0 when the player has allowed new devices since. From
	// PairingLimits::TOO_MANY_WRONG on it is shut, and nobody is told so again.
	void GoOnFrom(uint32_t wrong_codes);

	// ---- Any thread

	// Whether new devices may ask for a code, which they may if nothing is said. Those that are paired come in all the same. A code that is there goes; when that is
	// said while PairingScreen::ShowCode is called, at once, and the device hears that it may not ask.
	void Allow(bool new_devices) { m_allowed = new_devices; }
	// After too many wrong codes nobody may ask, whatever Allow says: the player has to say himself that he wants new devices again, which is AllowAgain, and the count begins anew.
	// Both are in memory only: a program that starts anew says how far it was (GoOnFrom).
	[[nodiscard]] bool IsShut() const { return m_shut; }
	void               AllowAgain() {
		m_forgive = true;
		m_shut    = false;
	}
	// The player does not want the code that is on the screen, or the device that asked. A tenth of a second later it is gone, and that device is not heard
	// for ten minutes; nobody else for ten seconds. A stranger with many addresses is back then: Allow(false) keeps him out.
	void TurnAway() { m_turn_away = true; }
	// All that are paired, in the order in which they came.
	[[nodiscard]] std::vector<PairedDevice> Devices() const;
	// It is not let in any more, and a HostSession tells it so and ends its connection. One that is not there finds out when it comes. False: it was not there; or, with
	// an error, it is still in the file. Then that is written later (Save), and only if it never can be the device is back with the next start.
	bool Remove(const PublicKey& device, Error& error);
	// False: one that was taken off the list is still in the file (Remove). True again as soon as that is written.
	[[nodiscard]] bool             IsRemovalSaved() const { return !m_still_in_file; }
	[[nodiscard]] bool             IsKnown(const PublicKey& device) const;
	[[nodiscard]] const PublicKey& Shown() const { return m_key.Shown(); } // MarkOf(it) is what Announcer says

	// HostSession says so of one that came in by its key: its connection stands, and is over. Neither waits for the disk; Save does.
	void Came(const PublicKey& device) { IsThere(device, true); }
	void Went(const PublicKey& device) { IsThere(device, false); }
	// And of one that says that it has unpaired this host.
	void Left(const PublicKey& device);
	// Writes down what is still to be written: when a device was there, and who was taken off the list when the file could not be written just then. Step does it as
	// well. False: it could not be done now either.
	bool Save();

	// ---- The thread that has the door

	// For Door::Open. What it points to changes only in Step.
	[[nodiscard]] Admits Admitted() const { return {.own = &m_key, .devices = &m_at_door, .asks = &m_asks}; }
	// Of Door::Got::Asks. Answers at once.
	void Take(Door::Asker asker, uint64_t now_us);
	// To be called about ten times in a second. It waits for nobody, but for the one that has just had the right code: up to two seconds.
	void Step(uint64_t now_us);
	// No more of it: what is on the screen goes. It may go on with the next Step.
	void Close();

private:
	enum class At : uint8_t { Nothing, Code, Proof }; // what is waited for

	void Say(TcpSocket& to, const PairingMessage& message);
	void End(CodeGone why);
	void Wrong(uint64_t now_us);
	void Hear(uint64_t now_us);
	void Hear(const PairingMessage& message, uint64_t now_us);
	void Broken(uint64_t now_us);
	CodeGone Swap(KnownDevice& device);
	bool     Store(const KnownDevices& devices, Error& error);
	CodeGone Keep(const PairingCard& card, KnownDevice& device, Error& error);
	void IsThere(const PublicKey& device, bool connected);
	void Look();

	PairingFiles      m_files;
	PairingName       m_name   = {};
	PairingScreen*    m_screen = nullptr;
	DeviceKey         m_key;
	std::atomic<bool> m_allowed {true};
	std::atomic<bool> m_turn_away {false};
	std::atomic<bool> m_shut {false};
	std::atomic<bool> m_forgive {false};

	std::mutex               m_file_mutex; // who changes the list has it until the file is written, so that the others need not wait for the disk
	mutable std::mutex       m_mutex;      // for these
	KnownDevices             m_devices;
	std::vector<PublicKey>   m_connected; // one for each connection: a device may have several to a service
	std::vector<KnownDevice> m_left; // for m_screen
	std::atomic<uint32_t>    m_changes {0};
	std::atomic<bool>        m_unsaved {false};
	std::atomic<bool>        m_still_in_file {false}; // somebody whom Remove took off the list
	std::atomic<bool>        m_has_left {false};

	// The door's thread.
	KnownDevices                                 m_at_door; // m_devices as of the last Step
	uint32_t                                     m_seen = 0;
	uint64_t                                     m_save_at = 0; // not before that
	bool                                         m_asks = false;
	PairingLimits                                m_limits;
	At                                           m_at = At::Nothing;
	TcpSocket                                    m_connection;
	Address                                      m_from;
	std::array<uint8_t, PAIRING_ASK_BYTES>       m_ask   = {};
	std::array<uint8_t, PAIRING_SHOWN_BYTES>     m_shown = {};
	Code                                         m_code;
	CodeExchange                                 m_exchange;
	uint64_t                                     m_until = 0;
	std::array<uint8_t, 1 + PAIRING_PROOF_BYTES> m_in    = {};
	size_t                                       m_here  = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_HOSTPAIRING_H_
