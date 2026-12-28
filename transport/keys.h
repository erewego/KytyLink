#ifndef KYTYLINK_TRANSPORT_KEYS_H_
#define KYTYLINK_TRANSPORT_KEYS_H_

#include "protocol/datagram.h"
#include "transport/error.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace KytyLink {

inline constexpr size_t KEY_BYTES = 32;

// Overwritten with zeros when it goes.
template <size_t N>
struct SecretBytes {
	alignas(16) std::array<uint8_t, N> bytes = {};

	SecretBytes()                              = default;
	SecretBytes(const SecretBytes&)            = default;
	SecretBytes& operator=(const SecretBytes&) = default;
	~SecretBytes();
};

void Wipe(std::span<uint8_t> bytes);
// What functions that were called before have left on the stack: libsodium does not wipe there the keys that it derives. (Its own sodium_stackzero does nothing
// unless it was built for it.) Enough for a build with optimisation; without any, libsodium's functions go more than ten times as deep.
void WipeStack();

// The first in a function: wipes when all else in it is over, whichever way it is left.
struct WipesStack {
	WipesStack()                             = default;
	WipesStack(const WipesStack&)            = delete;
	WipesStack& operator=(const WipesStack&) = delete;
	~WipesStack() { WipeStack(); }
};

template <size_t N>
SecretBytes<N>::~SecretBytes() {
	Wipe(bytes);
}

using Key = SecretBytes<KEY_BYTES>;

// Makes libsodium ready. False: the system gives no random numbers, and nothing here can be used.
bool CryptoReady(Error& error);

// Of a lasting key the half that others may see.
struct PublicKey {
	std::array<uint8_t, KEY_BYTES> bytes = {};

	bool operator==(const PublicKey& other) const; // takes equally long whatever is in them
};

// What both ends know and nobody else. There is none until one was set, and nothing works without.
class SessionSecret {
public:
	// False: not 32 bytes, or all of them zero, as memory is that nobody filled in.
	bool               Set(std::span<const uint8_t> bytes, Error& error);
	[[nodiscard]] bool Is() const { return m_is; }

private:
	friend class Handshake;

	Key  m_key;
	bool m_is = false;
};

// Both are good. AES is several times quicker where the processor has it, and is not to be had where it has not.
enum class CipherKind : uint8_t { None = 0, Aes256Gcm = 1, ChaCha20Poly1305 = 2 };

using CipherSet = uint8_t; // of CipherKind
CipherSet   CiphersHere();
const char* CipherName(CipherKind kind);

// The keys of one way for datagrams, both directions, and which side has them. They come from ControlWay::TakeKeys or MakeKeys. They are moved, never
// copied, and the place they left is wiped: two senders that both count from 1 with one key would give away what they say, and with AES the means to
// forge more.
//
// Why no two senders ever have the same key, whatever is copied before the keys are made, started again or played again: each of the two puts something into
// its key that it knows itself to be new, and relies on nobody for it.
// - The host's end is the process that sends. It draws the 32 random bytes that the keys are made of, at the moment it makes them, and has no way to
//   take them from outside. The same offer used twice, by it or by another, gives other keys.
// - The app's end mixes in the hash of its connection, which holds the throwaway key it made for that one, and the number of the keys, which it takes
//   only when it is higher than all before. A host that says the same random bytes twice gives it other keys all the same.
// This cannot help when a whole process is doubled that has its keys already: by fork, or a virtual machine that is set back to an earlier moment. Both then
// send with one key and the same numbers. Whoever does that asks for new keys afterwards.
class SessionKeys {
public:
	SessionKeys() = default;
	SessionKeys(SessionKeys&& other) noexcept { *this = std::move(other); }
	SessionKeys& operator=(SessionKeys&& other) noexcept;

	[[nodiscard]] bool       Is() const { return m_cipher != CipherKind::None; }
	[[nodiscard]] uint32_t   Session() const { return m_session; } // in the header of each datagram; no secret, and never 0 when there are keys
	[[nodiscard]] CipherKind Cipher() const { return m_cipher; }
	[[nodiscard]] Side       Own() const { return m_own; }

private:
	friend class ControlWay;
	friend class DatagramCipher;
	friend bool MakeKeys(std::span<const uint8_t> offer, SessionKeys& keys, std::span<uint8_t> share, Error& error);

	static SessionKeys From(std::span<const uint8_t> offer, const Key& random, Side own);

	uint32_t           m_session = 0;
	CipherKind         m_cipher  = CipherKind::None;
	Side               m_own     = Side::Host;
	std::array<Key, 2> m_datagrams; // by the side that sends
};

// For a service that holds the connection to the app while another process of the same machine and user streams:
//
//   service: ControlWay::OfferKeys -> an offer, no secret: which connection, which number, which cipher
//   streams: MakeKeys(offer)       -> its keys, and the share: the random bytes that they are made of, a secret
//   service: ControlWay::TellKeys(share) says it to the app, once
//
// Offer and share go through a pipe or a socket that only this user can open, never over a network and into no file.
inline constexpr size_t OFFER_BYTES = 80;
inline constexpr size_t SHARE_BYTES = 48;

// `share` has room for SHARE_BYTES; whoever has sent them wipes them. False: that is no offer, or this process has not the cipher.
bool MakeKeys(std::span<const uint8_t> offer, SessionKeys& keys, std::span<uint8_t> share, Error& error);

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_KEYS_H_
