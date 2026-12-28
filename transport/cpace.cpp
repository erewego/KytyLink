#include "transport/cpace.h"

#include <algorithm>
#include <sodium.h>
#include <string_view>

namespace KytyLink::CPace {

namespace {

static_assert(SHARE_BYTES == crypto_core_ristretto255_BYTES && KEY_BYTES == crypto_core_ristretto255_SCALARBYTES);
static_assert(ISK_BYTES == crypto_hash_sha512_BYTES && ISK_BYTES == crypto_core_ristretto255_HASHBYTES && TAG_BYTES == crypto_auth_hmacsha512_BYTES);

constexpr std::string_view DSI     = "CPaceRistretto255";
constexpr std::string_view DSI_ISK = "CPaceRistretto255_ISK";
constexpr std::string_view MAC     = "CPaceMac";
constexpr std::string_view SID_OUT = "CPaceSidOutput";

constexpr size_t BLOCK_BYTES = 128; // of SHA-512: H.s_in_bytes

Bytes BytesOf(std::string_view text) {
	return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
}

// A.1.1: a length with 7 bits in each byte, the lowest first. How many bytes it is.
size_t Leb128(size_t length, std::array<uint8_t, 10>& out) {
	size_t size = 0;
	do {
		out[size++] = static_cast<uint8_t>((length & 0x7fu) | (length > 0x7f ? 0x80u : 0u));
		length >>= 7u;
	} while (length != 0);
	return size;
}

size_t LvBytes(size_t length) {
	std::array<uint8_t, 10> ignored;
	return Leb128(length, ignored) + length;
}

class Sha512 {
public:
	Sha512() { crypto_hash_sha512_init(&m_state); }
	Sha512(const Sha512&)            = delete;
	Sha512& operator=(const Sha512&) = delete;
	~Sha512() { sodium_memzero(&m_state, sizeof(m_state)); }

	Sha512& Add(Bytes bytes) {
		crypto_hash_sha512_update(&m_state, bytes.data(), bytes.size());
		return *this;
	}
	// prepend_len; several of them are lv_cat.
	Sha512& Lv(Bytes bytes) {
		std::array<uint8_t, 10> length;
		return Add(Bytes(length).first(Leb128(bytes.size(), length))).Add(bytes);
	}
	void Final(std::span<uint8_t, 64> out) { crypto_hash_sha512_final(&m_state, out.data()); }

private:
	crypto_hash_sha512_state m_state;
};

} // namespace

void CalculateGenerator(const Input& input, Key& generator) {
	static constexpr std::array<uint8_t, BLOCK_BYTES> ZEROS = {};
	SecretBytes<64>                                   hash;
	const size_t                                      before = LvBytes(DSI.size()) + LvBytes(input.prs.size()) + 1;
	Sha512                                            all;
	all.Lv(BytesOf(DSI)).Lv(input.prs).Lv(Bytes(ZEROS).first(BLOCK_BYTES - std::min(before, BLOCK_BYTES))).Lv(input.ci).Lv(input.sid).Final(hash.bytes);
	crypto_core_ristretto255_from_hash(generator.bytes.data(), hash.bytes.data());
}

bool ScalarMultVfy(const Key& scalar, Bytes point, Key& out) {
	// (libsodium refuses what is no point, in another spelling than the usual one, or the neutral element, and a result that is that.)
	return point.size() == SHARE_BYTES && crypto_scalarmult_ristretto255(out.bytes.data(), scalar.bytes.data(), point.data()) == 0;
}

bool Run::Begin(const Input& input, Share& own) {
	randombytes_buf(m_scalar.bytes.data(), m_scalar.bytes.size());
	m_scalar.bytes.back() &= 0x0fu; // 8.3: 252 bits
	return Multiply(input, own);
}

bool Run::Multiply(const Input& input, Share& own) {
	const WipesStack wipes;
	Key              generator, share;
	CalculateGenerator(input, generator);
	m_begun = ScalarMultVfy(m_scalar, generator.bytes, share);
	own     = share.bytes;
	return m_begun;
}

bool Run::Finish(Bytes sid, Bytes theirs, const Said& a, const Said& b, Isk& isk) {
	const WipesStack wipes;
	Key              k;
	const bool       ok = m_begun && ScalarMultVfy(m_scalar, theirs, k);
	Forget();
	if (ok) {
		Sha512 all;
		all.Lv(BytesOf(DSI_ISK)).Lv(sid).Lv(k.bytes).Lv(a.share).Lv(a.ad).Lv(b.share).Lv(b.ad).Final(isk.bytes);
	}
	return ok;
}

void Run::Forget() {
	Wipe(m_scalar.bytes);
	m_begun = false;
}

void MakeTag(Bytes sid, const Isk& isk, const Said& said, Tag& tag) {
	const WipesStack             wipes;
	SecretBytes<64>              mac_key;
	crypto_auth_hmacsha512_state state;
	Sha512().Add(BytesOf(MAC)).Add(sid).Add(isk.bytes).Final(mac_key.bytes);
	crypto_auth_hmacsha512_init(&state, mac_key.bytes.data(), mac_key.bytes.size());
	for (const Bytes part: {said.share, said.ad}) {
		std::array<uint8_t, 10> length;
		crypto_auth_hmacsha512_update(&state, length.data(), Leb128(part.size(), length));
		crypto_auth_hmacsha512_update(&state, part.data(), part.size());
	}
	crypto_auth_hmacsha512_final(&state, tag.data());
	sodium_memzero(&state, sizeof(state));
}

std::array<uint8_t, 64> SidOutput(const Said& a, const Said& b) {
	std::array<uint8_t, 64> out;
	Sha512().Add(BytesOf(SID_OUT)).Lv(a.share).Lv(a.ad).Lv(b.share).Lv(b.ad).Final(out);
	return out;
}

} // namespace KytyLink::CPace
