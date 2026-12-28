#ifndef KYTYLINK_TRANSPORT_HANDSHAKE_H_
#define KYTYLINK_TRANSPORT_HANDSHAKE_H_

#include "protocol/pairing.h"
#include "transport/devices.h"
#include "transport/error.h"
#include "transport/keys.h"
#include "transport/noise.h"
#include "transport/record.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace KytyLink {

// Whom a host lets in: who knows the secret, or the devices that are paired with it, or both. What is null is not allowed.
struct Admits {
	const SessionSecret* secret  = nullptr;
	const DeviceKey*     own     = nullptr; // with `devices`
	const KnownDevices*  devices = nullptr;
	const bool*          asks    = nullptr; // true: who asks for a code gets to HostPairing. That lets nobody in
};

// How an app comes in: by a secret, or by its own lasting key and that of the host that it is paired with.
struct Introduction {
	SessionSecret secret;
	DeviceKey     own;
	PublicKey     host;

	Introduction() = default;
	Introduction(const SessionSecret& by): secret(by) {} // (a secret is one: no word needed)
	Introduction(const DeviceKey& mine, const PublicKey& theirs): own(mine), host(theirs) {}

	[[nodiscard]] bool Is() const { return secret.Is() || own.Is(); }
};

// The first three messages of a connection, without a socket. Both ways are patterns of the Noise specification:
//
//   by a secret (NNpsk0)         app -> host: 2 bytes, throwaway key, [ciphers]
//   by lasting keys (IK)         app -> host: 2 bytes, throwaway key, [the app's lasting key], [ciphers]
//   and in both                  host -> app: throwaway key, [the cipher]
//                                app -> host: [here] (record.h)
//
// What stands in [] is encrypted. The app speaks first and the host answers only one who may come in. The two bytes in the clear are the version and which
// of the two ways it is. They, and the protocol's name, are in the prologue: change them, and the two ends do not understand each other. The app says which
// way, by what it was given, and there is no falling back to the other.
//
// There is a third first message, which asks for a code on the host's screen (protocol/pairing.h). It begins with the same two bytes, and that is all that
// this class has to do with it.
//
// Nothing secret may ever go into the first message: whoever recorded it and steals the host's key, or the secret, years later can read it. For the other two
// he would need the throwaway keys, and those are gone.
//
// IK and not KK, the other pattern for two that know each other's keys: with KK the host has to know who calls before it can read anything, so the app would
// have to say it in the clear, or the host try all devices for each stranger. The rest is the same for both. docs/SECURITY.md says what they are good for.
class Handshake {
public:
	enum class Way : uint8_t { None = 0, Secret = 1, Paired = 2, Asks = 3 };

	static constexpr uint8_t VERSION        = 1; // of all that goes over the connection and in datagrams, as far as greetings do not settle it
	static constexpr size_t  HEAD_BYTES     = 2;
	static constexpr size_t  SECRET_ASKS    = HEAD_BYTES + Noise::DH_BYTES + 1 + Noise::SEAL_BYTES;
	static constexpr size_t  PAIRED_ASKS    = SECRET_ASKS + Noise::DH_BYTES + Noise::SEAL_BYTES;
	static constexpr size_t  MOST_ASKED     = PAIRED_ASKS;
	static_assert(PAIRING_ASK_BYTES <= MOST_ASKED);
	static constexpr size_t  ANSWER_BYTES   = Noise::DH_BYTES + 1 + Noise::SEAL_BYTES;

	using Answer = std::array<uint8_t, ANSWER_BYTES>;
	using Here   = std::array<uint8_t, Record::HERE_BYTES>;

	void Forget(); // whatever it knows by now

	// The app's end: the first message's size, or 0.
	size_t Ask(const SessionSecret& secret, CipherSet ciphers, std::span<uint8_t> out, Error& error);
	size_t Ask(const DeviceKey& own, const PublicKey& host, CipherSet ciphers, std::span<uint8_t> out, Error& error);
	// Then it is sure of the host, and `here` is to be sent.
	bool Answered(const Answer& answer, Here& here, Error& error);

	// The host's end. How long the first message is that begins like this; 0: none that this host takes.
	static size_t AskedBytes(std::span<const uint8_t, HEAD_BYTES> head, const Admits& admits, Error& error);
	// The app's throwaway key, which makes each first message another one.
	static std::span<const uint8_t, Noise::DH_BYTES> Throwaway(std::span<const uint8_t> asked) { return asked.subspan<HEAD_BYTES, Noise::DH_BYTES>(); }
	bool Asked(std::span<const uint8_t> asked, const Admits& admits, CipherSet ciphers, Answer& answer, Error& error);
	// Then it is sure of the app. Before, it may have been a recording.
	bool IsHere(Here& here, Error& error);

	[[nodiscard]] Way              By() const { return m_way; }
	[[nodiscard]] CipherKind       Cipher() const { return m_cipher; } // for datagrams. None: the two have none in common, and the app was told so
	[[nodiscard]] const PublicKey& Other() const { return m_noise.RemoteStatic(); } // its lasting key, with Way::Paired

private:
	friend class ControlWay;
	friend struct HandshakeKeys; // the tests, which look whether they are left anywhere

	size_t Ask(Way way, const Noise::HandshakeState::Known& known, CipherSet ciphers, std::span<uint8_t> out, Error& error);

	Noise::HandshakeState m_noise;
	Noise::CipherState    m_to_app, m_to_host;
	CipherSet             m_ciphers = 0;
	CipherKind            m_cipher  = CipherKind::None;
	Way                   m_way     = Way::None;
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_HANDSHAKE_H_
