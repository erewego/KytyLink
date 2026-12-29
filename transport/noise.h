#ifndef KYTYLINK_TRANSPORT_NOISE_H_
#define KYTYLINK_TRANSPORT_NOISE_H_

#include "transport/keys.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// The Noise Protocol Framework, revision 34 (https://noiseprotocol.org/noise.html), as far as KytyLink uses it: two patterns with 25519, ChaChaPoly
// and BLAKE2b. Names and order are the specification's, so that the two can be read side by side. It knows nothing of KytyLink; Handshake does.
namespace KytyLink {
class HandOver;
}

namespace KytyLink::Noise {

inline constexpr size_t DH_BYTES   = 32;
inline constexpr size_t HASH_BYTES = 64;
inline constexpr size_t SEAL_BYTES = 16; // what encrypting adds

using Hash = std::array<uint8_t, HASH_BYTES>;

struct KeyPair {
	Key       secret;
	PublicKey shown;

	static KeyPair Generate();
	static KeyPair From(const Key& secret);
};

// False: `theirs` is one of the few points for which the result is zero whatever the secret is. The specification lets an implementation go on with the
// zeros or stop; libsodium reports it, and here it ends the handshake.
bool Dh(const Key& secret, const PublicKey& theirs, Key& shared);

// 5.1. One key and the count of what was encrypted with it. There is no copy of one: both would count from the same number.
class CipherState {
public:
	CipherState()                              = default;
	CipherState(const CipherState&)            = delete;
	CipherState& operator=(const CipherState&) = delete;
	CipherState& operator=(CipherState&& other) noexcept; // which has none afterwards

	void               InitializeKey(const Key& key);
	[[nodiscard]] bool HasKey() const { return m_has_key; }
	void               SetNonce(uint64_t nonce) { m_n = nonce; }
	// `out` has the text's size and, with a key, SEAL_BYTES more; it may begin where the text does. False: the numbers are used up.
	bool EncryptWithAd(std::span<const uint8_t> ad, std::span<const uint8_t> plaintext, std::span<uint8_t> out);
	// `out` is smaller by SEAL_BYTES. False: not what was encrypted, and nothing of it is to be used. The count stays.
	bool DecryptWithAd(std::span<const uint8_t> ad, std::span<const uint8_t> ciphertext, std::span<uint8_t> out);
	void Rekey(); // the count goes on
	void Forget();

private:
	friend class KytyLink::HandOver; // of one that is wiped right after it

	static constexpr uint64_t RESERVED = UINT64_MAX;

	Key      m_k;
	uint64_t m_n       = 0;
	bool     m_has_key = false;
};

// 5.2.
class SymmetricState {
public:
	void InitializeSymmetric(std::span<const uint8_t> protocol_name);
	void MixKey(std::span<const uint8_t> input);
	void MixHash(std::span<const uint8_t> data);
	void MixKeyAndHash(std::span<const uint8_t> input);
	bool EncryptAndHash(std::span<const uint8_t> plaintext, std::span<uint8_t> out);
	bool DecryptAndHash(std::span<const uint8_t> ciphertext, std::span<uint8_t> out);
	void Split(CipherState& first, CipherState& second);
	void Forget();

	[[nodiscard]] const Hash& GetHandshakeHash() const { return m_h; }
	[[nodiscard]] size_t      Added() const { return m_cipher.HasKey() ? SEAL_BYTES : 0; } // to what is encrypted now

private:
	CipherState             m_cipher;
	SecretBytes<HASH_BYTES> m_ck;
	Hash                    m_h = {};
};

enum class Token : uint8_t { None, E, S, EE, ES, SE, SS, PSK };

struct Pattern {
	const char*                             protocol_name;
	bool                                    psk;             // has that token: then each "e" is mixed into the key as well (9.2)
	bool                                    knows_responder; // "<- s" before the first message
	std::array<std::array<Token, 4>, 2>     messages;        // the initiator's, the responder's
};

inline constexpr Pattern NN_PSK0 {"Noise_NNpsk0_25519_ChaChaPoly_BLAKE2b", true, false, {{{Token::PSK, Token::E}, {Token::E, Token::EE}}}};
inline constexpr Pattern IK {"Noise_IK_25519_ChaChaPoly_BLAKE2b", false, true,
                             {{{Token::E, Token::ES, Token::S, Token::SS}, {Token::E, Token::EE, Token::SE}}}};

// 5.3. After an error it is of no more use.
class HandshakeState {
public:
	// What the pattern does not need may be null.
	struct Known {
		const KeyPair*   s   = nullptr; // one's own lasting key
		const PublicKey* rs  = nullptr; // the other's
		const Key*       psk = nullptr;
	};

	// False: something that the pattern needs is missing. It stays until the last message, and so must `pattern`.
	bool Initialize(const Pattern& pattern, bool initiator, std::span<const uint8_t> prologue, const Known& known);
	// The message's size, or 0: an error.
	size_t WriteMessage(std::span<const uint8_t> payload, std::span<uint8_t> out);
	// `payload` has to be as large as what is in it.
	bool ReadMessage(std::span<const uint8_t> message, std::span<uint8_t> payload);
	// After the last message, once. `first` is for what the initiator says.
	bool Split(CipherState& first, CipherState& second);
	void Forget(); // its secrets; the hash and the other's key stay

	[[nodiscard]] const PublicKey& RemoteStatic() const { return m_rs; }
	[[nodiscard]] const Hash&      GetHandshakeHash() const { return m_symmetric.GetHandshakeHash(); }

private:
	friend struct FixedEphemeral; // the tests with published values, which say what the throwaway key is

	bool MixDh(Token token);
	bool Fail();

	const Pattern* m_pattern   = nullptr;
	bool           m_initiator = false;
	size_t         m_next      = 0; // message
	SymmetricState m_symmetric;
	KeyPair        m_s, m_e;
	PublicKey      m_rs, m_re;
	Key            m_psk;
	bool           m_has_e = false;
};

} // namespace KytyLink::Noise

#endif // KYTYLINK_TRANSPORT_NOISE_H_
