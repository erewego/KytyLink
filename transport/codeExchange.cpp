#include "transport/codeExchange.h"

#include "protocol/bytes.h"

#include <algorithm>
#include <sodium.h>
#include <string_view>

namespace KytyLink {

namespace {

static_assert(PAIRING_SHARE_BYTES == CPace::SHARE_BYTES && PAIRING_PROOF_BYTES == CPace::TAG_BYTES && PAIRING_KEY_BYTES == KEY_BYTES);

constexpr std::string_view ABOUT   = "KytyLink pairing";
constexpr std::string_view AD_APP  = "app";
constexpr std::string_view AD_HOST = "host";
constexpr std::string_view FOR     = "KytyLink pairing: NNpsk0";

CPace::Bytes BytesOf(std::string_view text) {
	return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
}

} // namespace

Code MakeCode() {
	Code     code;
	uint32_t number = randombytes_uniform(1000000);
	for (size_t i = CODE_DIGITS; i-- > 0; number /= 10) {
		code.bytes[i] = static_cast<uint8_t>('0' + number % 10);
	}
	return code;
}

bool ReadCode(std::span<const char> text, Code& code) {
	if (text.size() != CODE_DIGITS || !std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; })) {
		return false;
	}
	std::copy(text.begin(), text.end(), code.bytes.begin());
	return true;
}

bool CodeExchange::Begin(Side own, const Code& code, AskBytes ask, ShownBytes shown, PairingShare& share) {
	Forget();
	// lv_cat of the three. None is longer than 127, so each length is one byte.
	static_assert(ABOUT.size() < 128 && PAIRING_ASK_BYTES < 128 && PAIRING_SHOWN_BYTES < 128);
	std::array<uint8_t, 3 + ABOUT.size() + PAIRING_ASK_BYTES + PAIRING_SHOWN_BYTES> ci;
	ByteWriter                                                                      w(ci);
	for (const CPace::Bytes part: {BytesOf(ABOUT), CPace::Bytes(ask), CPace::Bytes(shown)}) {
		w.U8(static_cast<uint8_t>(part.size()));
		w.Bytes(part);
	}
	ByteWriter sid(m_sid);
	sid.Bytes(ask.subspan(2, PAIRING_RANDOM_BYTES));
	sid.Bytes(shown.subspan(1, PAIRING_RANDOM_BYTES));
	m_own = own;
	const CPace::Input input {.prs = std::span(code.bytes).first(CODE_DIGITS), .ci = ci, .sid = m_sid};
	const bool         ok = m_run.Begin(input, m_share);
	share                 = m_share;
	return ok;
}

bool CodeExchange::Meet(const PairingShare& theirs) {
	const bool        host = m_own == Side::Host;
	const CPace::Said a {.share = host ? theirs : m_share, .ad = BytesOf(AD_APP)};
	const CPace::Said b {.share = host ? m_share : theirs, .ad = BytesOf(AD_HOST)};
	m_met = theirs != m_share && m_run.Finish(m_sid, theirs, a, b, m_isk); // the first: somebody gives us our own words back
	if (m_met) {
		CPace::MakeTag(m_sid, m_isk, host ? b : a, m_own_proof);
		CPace::MakeTag(m_sid, m_isk, host ? a : b, m_their_proof);
	}
	m_run.Forget();
	return m_met;
}

bool CodeExchange::IsRight(const PairingProof& theirs) {
	m_right = m_met && sodium_memcmp(theirs.data(), m_their_proof.data(), theirs.size()) == 0;
	m_met   = false;
	if (!m_right) {
		Forget();
	}
	return m_right;
}

bool CodeExchange::Secret(SessionSecret& secret) const {
	const WipesStack                             wipes;
	SecretBytes<crypto_kdf_hkdf_sha512_KEYBYTES> key;
	Key                                          psk;
	Error                                        ignored;
	if (!m_right) {
		return false;
	}
	crypto_kdf_hkdf_sha512_extract(key.bytes.data(), m_sid.data(), m_sid.size(), m_isk.bytes.data(), m_isk.bytes.size());
	crypto_kdf_hkdf_sha512_expand(psk.bytes.data(), psk.bytes.size(), FOR.data(), FOR.size(), key.bytes.data());
	return secret.Set(psk.bytes, ignored);
}

void CodeExchange::Forget() {
	m_run.Forget();
	Wipe(m_isk.bytes);
	Wipe(m_own_proof);
	Wipe(m_their_proof);
	m_met = m_right = false;
}

HostMark MarkOf(const PublicKey& key) {
	constexpr std::string_view NAME = "KytyLink host";
	std::array<uint8_t, 16>    hash;
	HostMark                   mark = {};
	crypto_generichash_state   state;
	crypto_generichash_init(&state, nullptr, 0, hash.size());
	crypto_generichash_update(&state, reinterpret_cast<const uint8_t*>(NAME.data()), NAME.size());
	crypto_generichash_update(&state, key.bytes.data(), key.bytes.size());
	crypto_generichash_final(&state, hash.data(), hash.size());
	sodium_bin2hex(mark.data(), mark.size(), hash.data(), (mark.size() - 1) / 2);
	return mark;
}

} // namespace KytyLink
