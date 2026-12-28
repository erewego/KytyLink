#include "transport/keys.h"

#include "protocol/bytes.h"
#include "transport/offer.h"

#include <algorithm>
#include <sodium.h>

namespace KytyLink {

namespace {

// Each key has one use.
enum class Use : uint64_t { DatagramsOfHost = 1, DatagramsOfApp = 2, SessionNumber = 3 };

constexpr char CONTEXT[] = "KLdatagr";
static_assert(sizeof(CONTEXT) == crypto_kdf_CONTEXTBYTES + 1);
static_assert(KEY_BYTES == crypto_kdf_KEYBYTES && KEY_BYTES == crypto_generichash_KEYBYTES);

void Derive(std::span<uint8_t> out, const Key& from, Use use) {
	crypto_kdf_derive_from_key(out.data(), out.size(), static_cast<uint64_t>(use), CONTEXT, from.bytes.data());
}

} // namespace

void Wipe(std::span<uint8_t> bytes) {
	sodium_memzero(bytes.data(), bytes.size());
}

#ifdef _MSC_VER
__declspec(noinline)
#else
__attribute__((noinline))
#endif
void WipeStack() {
	std::array<uint8_t, 8192> below; // 2048 were enough for gcc and clang
	Wipe(below);
}

bool CryptoReady(Error& error) {
	if (sodium_init() < 0) {
		error.Set("the ciphers cannot be used: the system gives no random numbers");
		return false;
	}
	return true;
}

bool PublicKey::operator==(const PublicKey& other) const {
	return sodium_memcmp(bytes.data(), other.bytes.data(), bytes.size()) == 0;
}

bool SessionSecret::Set(std::span<const uint8_t> bytes, Error& error) {
	m_is = false;
	if (!CryptoReady(error)) {
		return false;
	}
	if (bytes.size() != KEY_BYTES || sodium_is_zero(bytes.data(), bytes.size()) != 0) {
		error.Set("that is no secret: it has to be 32 random bytes");
		return false;
	}
	std::copy(bytes.begin(), bytes.end(), m_key.bytes.begin());
	m_is = true;
	return true;
}

CipherSet CiphersHere() {
	const bool aes = sodium_init() >= 0 && crypto_aead_aes256gcm_is_available() != 0;
	return static_cast<CipherSet>(static_cast<int>(CipherKind::ChaCha20Poly1305) | (aes ? static_cast<int>(CipherKind::Aes256Gcm) : 0));
}

const char* CipherName(CipherKind kind) {
	switch (kind) {
		case CipherKind::Aes256Gcm: return "AES-256-GCM";
		case CipherKind::ChaCha20Poly1305: return "ChaCha20-Poly1305";
		case CipherKind::None: break;
	}
	return "none";
}

SessionKeys& SessionKeys::operator=(SessionKeys&& other) noexcept {
	if (this != &other) {
		m_session   = std::exchange(other.m_session, 0);
		m_cipher    = std::exchange(other.m_cipher, CipherKind::None);
		m_own       = other.m_own;
		m_datagrams = other.m_datagrams;
		for (auto& key: other.m_datagrams) {
			Wipe(key.bytes);
		}
	}
	return *this;
}

// The whole offer goes in: another connection, number or cipher is another key.
SessionKeys SessionKeys::From(std::span<const uint8_t> offer, const Key& random, Side own) {
	SessionKeys             keys;
	Key                     all;
	std::array<uint8_t, 16> number = {};
	crypto_generichash(all.bytes.data(), all.bytes.size(), offer.data(), offer.size(), random.bytes.data(), random.bytes.size());
	Derive(keys.m_datagrams[static_cast<size_t>(Side::Host)].bytes, all, Use::DatagramsOfHost);
	Derive(keys.m_datagrams[static_cast<size_t>(Side::App)].bytes, all, Use::DatagramsOfApp);
	Derive(number, all, Use::SessionNumber);
	keys.m_session = std::max(ByteReader(number).U32(), 1u);
	keys.m_cipher  = Offer::Read(offer).cipher;
	keys.m_own     = own;
	WipeStack();
	return keys;
}

bool MakeKeys(std::span<const uint8_t> offer, SessionKeys& keys, std::span<uint8_t> share, Error& error) {
	const auto what = Offer::Read(offer);
	keys            = {};
	if (what.cipher == CipherKind::None || share.size() != SHARE_BYTES) {
		error.Set("that is no offer of keys");
		return false;
	}
	if ((CiphersHere() & static_cast<CipherSet>(what.cipher)) == 0) { // which also makes the ciphers ready in this process
		error.Set("the keys that were offered are for a cipher that this machine does not have");
		return false;
	}
	Key random;
	randombytes_buf(random.bytes.data(), random.bytes.size());
	keys = SessionKeys::From(offer, random, Side::Host);
	Share::Write(share, keys.Session(), what.number, random);
	return true;
}

Offer Offer::Read(std::span<const uint8_t> bytes) {
	ByteReader r(bytes);
	Offer      offer;
	const bool ours   = r.U32() == MAGIC;
	const auto cipher = static_cast<CipherKind>(r.U8());
	const bool plain  = r.U8() == 0 && r.U16() == 0;
	offer.number      = r.U64();
	r.Bytes(CONNECTION_BYTES);
	const bool known = cipher == CipherKind::Aes256Gcm || cipher == CipherKind::ChaCha20Poly1305;
	if (ours && plain && known && offer.number != 0 && r.Ok() && r.Left() == 0) {
		offer.cipher = cipher;
	}
	return offer;
}

void Offer::Write(std::span<uint8_t, OFFER_BYTES> out, std::span<const uint8_t, CONNECTION_BYTES> connection) const {
	static_assert(OFFER_BYTES == 16 + CONNECTION_BYTES);
	ByteWriter w(out);
	w.U32(MAGIC);
	w.U8(static_cast<uint8_t>(cipher));
	w.U8(0);
	w.U16(0);
	w.U64(number);
	w.Bytes(connection);
}

bool Share::Read(std::span<const uint8_t> bytes, Share& share) {
	ByteReader r(bytes);
	const bool ours   = r.U32() == MAGIC;
	share.session     = r.U32();
	share.number      = r.U64();
	const auto random = r.Bytes(KEY_BYTES);
	std::copy(random.begin(), random.end(), share.random.bytes.begin());
	return ours && r.Ok() && r.Left() == 0;
}

void Share::Write(std::span<uint8_t> out, uint32_t session, uint64_t number, const Key& random) {
	static_assert(SHARE_BYTES == 16 + KEY_BYTES);
	ByteWriter w(out);
	w.U32(MAGIC);
	w.U32(session);
	w.U64(number);
	w.Bytes(random.bytes);
}

} // namespace KytyLink
