#ifndef KYTYLINK_TRANSPORT_CONTROLWAY_H_
#define KYTYLINK_TRANSPORT_CONTROLWAY_H_

#include "protocol/control.h"
#include "protocol/datagram.h"
#include "transport/devices.h"
#include "transport/error.h"
#include "transport/handshake.h"
#include "transport/keys.h"
#include "transport/noise.h"
#include "transport/record.h"
#include "transport/tcpSocket.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>

namespace KytyLink {

// The connection that keeps order, encrypted, and where the keys for datagrams come from. There is no other way to get any.
//
// The app begins one with Begin, a host gets it from its Door. The handshake is Handshake's; what is said afterwards is encrypted with the two keys that it
// ends with, one for each direction (record.h).
//
// Any thread may send, one at a time receives.
class ControlWay {
public:
	enum class Got : uint8_t {
		Message,
		Nothing, // until then
		Ended,   // the other end said that this is all
		Broken   // cut, or changed on the way
	};

	~ControlWay();

	// The app's end. Takes over a connection. False: it did not come about, and WasCut says whether that is about the key. `ciphers`: CiphersHere(), or fewer to try one of them.
	// With a secret that both know and nobody else,
	bool Begin(TcpSocket connection, const SessionSecret& secret, CipherSet ciphers, uint64_t until_us, Error& error);
	// or with this device's own key and that of the host it is paired with. One is never tried after the other.
	bool Begin(TcpSocket connection, const DeviceKey& own, const PublicKey& host, CipherSet ciphers, uint64_t until_us, Error& error);

	// The host's end without a door, on a connection that it has already: only where one secret was just made for one app, as pairing does. Not for strangers:
	// they could hold up the caller until then.
	bool Answer(TcpSocket connection, const SessionSecret& secret, uint64_t until_us, Error& error);

	// 1 to MAX_CONTROL bytes. False: the connection is over. Messages of several threads go one behind the other.
	bool Send(std::span<const uint8_t> message, Error& error);
	// Its bytes stay until the next call.
	Got Receive(uint64_t until_us, std::span<const uint8_t>& message, Error& error);
	// Says that this is all, and gives the other end until then to say the same. No other thread may be using it.
	void End(uint64_t until_us);

	// The keys for a DatagramWay. After the end of the connection there are none.
	// Host: new ones with each call, and the app is told them. Then comes the message that says where its datagrams go.
	// App: those that the host said last, once. They are there when a message is that the host sent after them; until then, none.
	[[nodiscard]] SessionKeys TakeKeys();
	[[nodiscard]] CipherKind  Cipher() const { return m_cipher; } // for datagrams

	// The same for a host whose datagrams another process sends: keys.h says how. An offer takes the place of the one before.
	bool OfferKeys(std::span<uint8_t, OFFER_BYTES> offer, Error& error);
	// Wipes `share`. False: it belongs to no offer that is open, or the connection is over.
	bool TellKeys(std::span<uint8_t> share, Error& error);

	[[nodiscard]] Address Local() const { return m_connection.Local(); }
	// For a connection over which much goes that can wait: no more than about so much of it lies in the system on its way, so that what is said later is there soon, and one that takes
	// nothing costs no more memory than that.
	void KeepShort(uint32_t bytes) { m_connection.KeepShort(bytes); }
	// It did not end but was cut. A host does that at its door to make room when too many come (Door); one that refuses a key ends the connection.
	[[nodiscard]] bool WasCut() const { return m_was_cut || m_connection.WasCut(); }
	// Host: which paired device this is; null: it came in by a secret.
	[[nodiscard]] const PublicKey* Device() const { return m_device ? &*m_device : nullptr; }

private:
	friend class Door;
	friend class HandOver; // which takes all of it out of one and into one of another process

	template <typename Ask>
	bool Begin(TcpSocket connection, uint64_t until_us, Error& error, Ask ask);
	bool Shake(TcpSocket& connection, Handshake& handshake, std::span<const uint8_t> asked, uint64_t until_us, Error& error);
	void Start(TcpSocket connection, Side own, Handshake& handshake);
	bool SendSealed(Record::Kind kind, std::span<const uint8_t> what, uint64_t until_us, Error& error);
	bool NoteKeys(std::span<const uint8_t> said);
	void Forget();

	using Offered = std::array<uint8_t, OFFER_BYTES>;

	TcpSocket                m_connection;
	Side                     m_own    = Side::Host;
	CipherKind               m_cipher = CipherKind::None;
	Noise::Hash              m_hash   = {}; // of the handshake; no secret
	std::optional<PublicKey> m_device;
	std::mutex               m_sending;
	Noise::CipherState       m_to_send;
	Noise::CipherState       m_to_receive;
	std::atomic<bool>        m_over {true};
	std::atomic<bool>        m_ended {false}; // by the other end
	bool                     m_was_cut = false; // in the handshake

	std::mutex  m_keys_mutex; // for the next three
	uint64_t    m_number = 0; // of the newest keys: offered by the host, taken by the app
	bool        m_open   = false; // host: that offer was not answered yet
	SessionKeys m_keys;           // app: said and not taken

	std::array<uint8_t, Record::MAX_BYTES> m_out     = {};
	std::array<uint8_t, Record::MAX_BYTES> m_in      = {};
	size_t                                 m_in_here = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_CONTROLWAY_H_
