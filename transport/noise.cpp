#include "transport/noise.h"

#include "protocol/bytes.h"

#include <algorithm>
#include <cstring>
#include <sodium.h>

namespace KytyLink::Noise {

namespace {

constexpr size_t BLOCK_BYTES = 128; // of BLAKE2b

static_assert(HASH_BYTES == crypto_generichash_BYTES_MAX && DH_BYTES == crypto_scalarmult_BYTES && DH_BYTES == crypto_scalarmult_SCALARBYTES);
static_assert(KEY_BYTES == DH_BYTES && KEY_BYTES == crypto_aead_chacha20poly1305_ietf_KEYBYTES);
static_assert(SEAL_BYTES == crypto_aead_chacha20poly1305_ietf_ABYTES && crypto_aead_chacha20poly1305_ietf_NPUBBYTES == 12);

using Nonce       = std::array<uint8_t, 12>;
using SecretHash  = SecretBytes<HASH_BYTES>;
using SomeBytes   = std::span<const uint8_t>;

Nonce NonceOf(uint64_t n) {
	Nonce      nonce = {};
	ByteWriter w(nonce);
	w.U32(0);
	w.U64(n);
	return nonce;
}

// HASH(one || two)
void HashOf(std::span<uint8_t, HASH_BYTES> out, SomeBytes one, SomeBytes two) {
	crypto_generichash_state state;
	crypto_generichash_init(&state, nullptr, 0, HASH_BYTES);
	crypto_generichash_update(&state, one.data(), one.size());
	crypto_generichash_update(&state, two.data(), two.size());
	crypto_generichash_final(&state, out.data(), out.size());
	sodium_memzero(&state, sizeof(state));
}

// HMAC (RFC 2104) with that hash, not BLAKE2b's own keyed mode: so the specification has it. The key is never longer than a block.
void Hmac(std::span<uint8_t, HASH_BYTES> out, SomeBytes key, SomeBytes data) {
	SecretBytes<BLOCK_BYTES> inner, outer;
	SecretHash               first;
	std::copy(key.begin(), key.end(), inner.bytes.begin());
	outer = inner;
	for (size_t i = 0; i < BLOCK_BYTES; i++) {
		inner.bytes[i] ^= 0x36;
		outer.bytes[i] ^= 0x5c;
	}
	HashOf(first.bytes, inner.bytes, data);
	HashOf(out, outer.bytes, first.bytes);
}

// HKDF (4.3) with as many outputs as there are in `out`, two or three.
void Hkdf(const SecretHash& chaining_key, SomeBytes input, std::span<SecretHash> out) {
	SecretHash                  temp;
	SecretBytes<HASH_BYTES + 1> data;
	Hmac(temp.bytes, chaining_key.bytes, input);
	for (size_t i = 0; i < out.size(); i++) {
		size_t size = 0;
		if (i != 0) {
			std::copy(out[i - 1].bytes.begin(), out[i - 1].bytes.end(), data.bytes.begin());
			size = HASH_BYTES;
		}
		data.bytes[size] = static_cast<uint8_t>(i + 1);
		Hmac(out[i].bytes, temp.bytes, SomeBytes(data.bytes).first(size + 1));
	}
}

Key FirstHalf(const SecretHash& hash) {
	Key key;
	std::copy_n(hash.bytes.begin(), KEY_BYTES, key.bytes.begin());
	return key;
}

} // namespace

KeyPair KeyPair::Generate() {
	Key secret;
	randombytes_buf(secret.bytes.data(), secret.bytes.size());
	return From(secret);
}

KeyPair KeyPair::From(const Key& secret) {
	KeyPair pair;
	pair.secret = secret;
	crypto_scalarmult_base(pair.shown.bytes.data(), secret.bytes.data());
	return pair;
}

bool Dh(const Key& secret, const PublicKey& theirs, Key& shared) {
	return crypto_scalarmult(shared.bytes.data(), secret.bytes.data(), theirs.bytes.data()) == 0;
}

CipherState& CipherState::operator=(CipherState&& other) noexcept {
	if (this != &other) {
		m_k       = other.m_k;
		m_n       = other.m_n;
		m_has_key = other.m_has_key;
		other.Forget();
	}
	return *this;
}

void CipherState::InitializeKey(const Key& key) {
	m_k       = key;
	m_n       = 0;
	m_has_key = true;
}

void CipherState::Forget() {
	Wipe(m_k.bytes);
	m_n       = 0;
	m_has_key = false;
}

bool CipherState::EncryptWithAd(SomeBytes ad, SomeBytes plaintext, std::span<uint8_t> out) {
	if (out.size() != plaintext.size() + (m_has_key ? SEAL_BYTES : 0) || (m_has_key && m_n == RESERVED)) {
		return false;
	}
	if (!m_has_key) {
		std::copy(plaintext.begin(), plaintext.end(), out.begin());
		return true;
	}
	const auto nonce = NonceOf(m_n++);
	return crypto_aead_chacha20poly1305_ietf_encrypt(out.data(), nullptr, plaintext.data(), plaintext.size(), ad.data(), ad.size(), nullptr, nonce.data(),
	                                                 m_k.bytes.data()) == 0;
}

bool CipherState::DecryptWithAd(SomeBytes ad, SomeBytes ciphertext, std::span<uint8_t> out) {
	if (ciphertext.size() != out.size() + (m_has_key ? SEAL_BYTES : 0) || (m_has_key && m_n == RESERVED)) {
		return false;
	}
	if (!m_has_key) {
		std::copy(ciphertext.begin(), ciphertext.end(), out.begin());
		return true;
	}
	const auto nonce = NonceOf(m_n);
	if (crypto_aead_chacha20poly1305_ietf_decrypt(out.data(), nullptr, nullptr, ciphertext.data(), ciphertext.size(), ad.data(), ad.size(), nonce.data(),
	                                              m_k.bytes.data()) != 0) {
		return false;
	}
	m_n++;
	return true;
}

// REKEY(k): what 32 zeros become under the number that nothing else uses, without its seal.
void CipherState::Rekey() {
	SecretBytes<KEY_BYTES + SEAL_BYTES> sealed;
	const auto                          nonce = NonceOf(RESERVED);
	crypto_aead_chacha20poly1305_ietf_encrypt(sealed.bytes.data(), nullptr, sealed.bytes.data(), KEY_BYTES, nullptr, 0, nullptr, nonce.data(),
	                                          m_k.bytes.data());
	std::copy_n(sealed.bytes.begin(), KEY_BYTES, m_k.bytes.begin());
}

void SymmetricState::InitializeSymmetric(SomeBytes protocol_name) {
	m_h = {};
	if (protocol_name.size() <= HASH_BYTES) {
		std::copy(protocol_name.begin(), protocol_name.end(), m_h.begin());
	} else {
		HashOf(m_h, protocol_name, {});
	}
	m_ck.bytes = m_h;
	m_cipher.Forget();
}

void SymmetricState::MixKey(SomeBytes input) {
	std::array<SecretHash, 2> out;
	Hkdf(m_ck, input, out);
	m_ck = out[0];
	m_cipher.InitializeKey(FirstHalf(out[1]));
}

void SymmetricState::MixHash(SomeBytes data) {
	Hash h;
	HashOf(h, m_h, data);
	m_h = h;
}

void SymmetricState::MixKeyAndHash(SomeBytes input) {
	std::array<SecretHash, 3> out;
	Hkdf(m_ck, input, out);
	m_ck = out[0];
	MixHash(out[1].bytes);
	m_cipher.InitializeKey(FirstHalf(out[2]));
}

bool SymmetricState::EncryptAndHash(SomeBytes plaintext, std::span<uint8_t> out) {
	if (!m_cipher.EncryptWithAd(m_h, plaintext, out)) {
		return false;
	}
	MixHash(out);
	return true;
}

bool SymmetricState::DecryptAndHash(SomeBytes ciphertext, std::span<uint8_t> out) {
	if (!m_cipher.DecryptWithAd(m_h, ciphertext, out)) {
		return false;
	}
	MixHash(ciphertext);
	return true;
}

void SymmetricState::Split(CipherState& first, CipherState& second) {
	std::array<SecretHash, 2> out;
	Hkdf(m_ck, {}, out);
	first.InitializeKey(FirstHalf(out[0]));
	second.InitializeKey(FirstHalf(out[1]));
}

void SymmetricState::Forget() {
	m_cipher.Forget();
	Wipe(m_ck.bytes);
}

bool HandshakeState::Initialize(const Pattern& pattern, bool initiator, SomeBytes prologue, const Known& known) {
	const auto has = [&](Token token) {
		const auto& own = pattern.messages[initiator ? 0 : 1];
		return std::find(own.begin(), own.end(), token) != own.end();
	};
	Forget();
	const bool own_static = has(Token::S) || (!initiator && pattern.knows_responder);
	if ((pattern.psk && known.psk == nullptr) || (own_static && known.s == nullptr) || (initiator && pattern.knows_responder && known.rs == nullptr)) {
		return false;
	}
	m_pattern   = &pattern;
	m_initiator = initiator;
	m_next      = 0;
	m_has_e     = false;
	m_rs        = {};
	m_re        = {};
	if (known.s != nullptr) {
		m_s = *known.s;
	}
	if (known.psk != nullptr) {
		m_psk = *known.psk;
	}
	if (initiator && pattern.knows_responder) {
		m_rs = *known.rs;
	}
	m_symmetric.InitializeSymmetric({reinterpret_cast<const uint8_t*>(pattern.protocol_name), std::strlen(pattern.protocol_name)});
	m_symmetric.MixHash(prologue);
	if (pattern.knows_responder) {
		m_symmetric.MixHash(initiator ? m_rs.bytes : m_s.shown.bytes);
	}
	return true;
}

// For those of two letters: the first is whose key of the initiator's, the second of the responder's.
bool HandshakeState::MixDh(Token token) {
	const bool ephemeral_of_initiator = token == Token::EE || token == Token::ES;
	const bool ephemeral_of_responder = token == Token::EE || token == Token::SE;
	const bool own                    = m_initiator ? ephemeral_of_initiator : ephemeral_of_responder;
	const bool theirs                 = m_initiator ? ephemeral_of_responder : ephemeral_of_initiator;
	Key        shared;
	if (!Dh((own ? m_e : m_s).secret, theirs ? m_re : m_rs, shared)) {
		return false;
	}
	m_symmetric.MixKey(shared.bytes);
	return true;
}

size_t HandshakeState::WriteMessage(SomeBytes payload, std::span<uint8_t> out) {
	if (m_pattern == nullptr || m_next >= m_pattern->messages.size() || (m_next == 0) != m_initiator) {
		Fail();
		return 0;
	}
	size_t     at  = 0;
	const auto add = [&](SomeBytes bytes, bool sealed) {
		const size_t size = bytes.size() + (sealed ? m_symmetric.Added() : 0);
		if (size > out.size() - at) {
			return false;
		}
		const auto place = out.subspan(at, size);
		at += size;
		if (sealed) {
			return m_symmetric.EncryptAndHash(bytes, place);
		}
		std::copy(bytes.begin(), bytes.end(), place.begin());
		m_symmetric.MixHash(bytes);
		return true;
	};
	for (const Token token: m_pattern->messages[m_next]) {
		bool ok = true;
		switch (token) {
			case Token::None: break;
			case Token::E:
				if (!m_has_e) {
					m_e     = KeyPair::Generate();
					m_has_e = true;
				}
				ok = add(m_e.shown.bytes, false);
				if (m_pattern->psk) {
					m_symmetric.MixKey(m_e.shown.bytes);
				}
				break;
			case Token::S: ok = add(m_s.shown.bytes, true); break;
			case Token::PSK: m_symmetric.MixKeyAndHash(m_psk.bytes); break;
			default: ok = MixDh(token); break;
		}
		if (!ok) {
			Fail();
			return 0;
		}
	}
	if (!add(payload, true)) {
		Fail();
		return 0;
	}
	m_next++;
	return at;
}

bool HandshakeState::ReadMessage(SomeBytes message, std::span<uint8_t> payload) {
	if (m_pattern == nullptr || m_next >= m_pattern->messages.size() || (m_next == 0) == m_initiator) {
		return Fail();
	}
	const auto take = [&](size_t size) {
		const auto part = message.first(std::min(size, message.size()));
		message         = message.subspan(part.size());
		return part;
	};
	for (const Token token: m_pattern->messages[m_next]) {
		bool ok = true;
		switch (token) {
			case Token::None: break;
			case Token::E: {
				const auto part = take(DH_BYTES);
				ok              = part.size() == DH_BYTES;
				if (ok) {
					std::copy(part.begin(), part.end(), m_re.bytes.begin());
					m_symmetric.MixHash(part);
					if (m_pattern->psk) {
						m_symmetric.MixKey(part);
					}
				}
				break;
			}
			case Token::S: ok = m_symmetric.DecryptAndHash(take(DH_BYTES + m_symmetric.Added()), m_rs.bytes); break;
			case Token::PSK: m_symmetric.MixKeyAndHash(m_psk.bytes); break;
			default: ok = MixDh(token); break;
		}
		if (!ok) {
			return Fail();
		}
	}
	if (!m_symmetric.DecryptAndHash(message, payload)) {
		return Fail();
	}
	m_next++;
	return true;
}

bool HandshakeState::Split(CipherState& first, CipherState& second) {
	if (m_pattern == nullptr || m_next != m_pattern->messages.size()) {
		return Fail();
	}
	m_symmetric.Split(first, second);
	Forget();
	return true;
}

bool HandshakeState::Fail() {
	Forget();
	return false;
}

void HandshakeState::Forget() {
	m_pattern = nullptr;
	m_has_e   = false;
	m_symmetric.Forget();
	Wipe(m_s.secret.bytes);
	Wipe(m_e.secret.bytes);
	Wipe(m_psk.bytes);
}

} // namespace KytyLink::Noise
