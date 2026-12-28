#include "transport/datagramCipher.h"

#include "protocol/bytes.h"

#include <algorithm>
#include <mutex>
#include <sodium.h>

namespace KytyLink {

namespace {

constexpr char ROUND_CONTEXT[] = "KLrounds";

static_assert(sizeof(ROUND_CONTEXT) == crypto_kdf_CONTEXTBYTES + 1);
static_assert(KEY_BYTES == crypto_kdf_KEYBYTES && KEY_BYTES == crypto_aead_aes256gcm_KEYBYTES && KEY_BYTES == crypto_aead_chacha20poly1305_ietf_KEYBYTES);
static_assert(TAG_BYTES == crypto_aead_aes256gcm_ABYTES && TAG_BYTES == crypto_aead_chacha20poly1305_ietf_ABYTES);
static_assert(crypto_aead_aes256gcm_NPUBBYTES == 12 && crypto_aead_chacha20poly1305_ietf_NPUBBYTES == 12);
static_assert(sizeof(crypto_aead_aes256gcm_state) <= 512 && alignof(crypto_aead_aes256gcm_state) <= 16);

using Nonce = std::array<uint8_t, 12>;

Nonce NonceOf(const Header& header) {
	Nonce      nonce = {};
	ByteWriter w(nonce);
	w.U32(static_cast<uint32_t>(header.from));
	w.U64(header.sequence);
	return nonce;
}

const crypto_aead_aes256gcm_state* Aes(const SecretBytes<512>& prepared) {
	return reinterpret_cast<const crypto_aead_aes256gcm_state*>(prepared.bytes.data());
}

} // namespace

DatagramCipher::RoundKey& DatagramCipher::Prepare(RoundKeys& keys, Side from, uint64_t round) const {
	auto& one = keys[round % 2];
	if (one.round != round) {
		crypto_kdf_derive_from_key(one.key.bytes.data(), one.key.bytes.size(), round, ROUND_CONTEXT, m_keys[static_cast<size_t>(from)].bytes.data());
		if (m_kind == CipherKind::Aes256Gcm) {
			crypto_aead_aes256gcm_beforenm(reinterpret_cast<crypto_aead_aes256gcm_state*>(one.aes.bytes.data()), one.key.bytes.data());
		}
		one.round = round;
		WipeStack();
	}
	return one;
}

bool DatagramCipher::SealWith(const RoundKey& with, const Header& header, std::span<const uint8_t> header_bytes, std::span<uint8_t> body,
                              std::span<uint8_t, TAG_BYTES> tag) const {
	const auto nonce = NonceOf(header);
	if (m_kind == CipherKind::Aes256Gcm) {
		return crypto_aead_aes256gcm_encrypt_detached_afternm(body.data(), tag.data(), nullptr, body.data(), body.size(), header_bytes.data(),
		                                                      header_bytes.size(), nullptr, nonce.data(), Aes(with.aes)) == 0;
	}
	return m_kind == CipherKind::ChaCha20Poly1305 &&
	       crypto_aead_chacha20poly1305_ietf_encrypt_detached(body.data(), tag.data(), nullptr, body.data(), body.size(), header_bytes.data(),
	                                                          header_bytes.size(), nullptr, nonce.data(), with.key.bytes.data()) == 0;
}

bool DatagramCipher::Seal(const Header& header, std::span<const uint8_t, HEADER_BYTES> header_bytes, std::span<uint8_t> body,
                          std::span<uint8_t, TAG_BYTES> tag) {
	if (header.from != m_own || header.sequence == 0) {
		return false;
	}
	const uint64_t round = header.sequence / m_key_datagrams;
	{
		const std::shared_lock lock(m_sending_mutex);
		if (m_sending[round % 2].round == round) {
			return SealWith(m_sending[round % 2], header, header_bytes, body, tag);
		}
	}
	const std::unique_lock lock(m_sending_mutex);
	return SealWith(Prepare(m_sending, m_own, round), header, header_bytes, body, tag);
}

bool DatagramCipher::Open(const Header& header, std::span<const uint8_t, HEADER_BYTES> header_bytes, std::span<uint8_t> body,
                          std::span<const uint8_t, TAG_BYTES> tag) {
	const uint64_t round = header.sequence / m_key_datagrams;
	// Further ahead than the next key nothing real can be, and it would make us prepare a key for each forged one.
	if (header.from == m_own || round > m_newest_round + 1 || m_refused >= MOST_REFUSED) {
		return false;
	}
	const auto nonce = NonceOf(header);
	int        wrong = -1;
	if (m_kind == CipherKind::Aes256Gcm) {
		const auto& with = Prepare(m_receiving, header.from, round);
		wrong            = crypto_aead_aes256gcm_decrypt_detached_afternm(body.data(), nullptr, body.data(), body.size(), tag.data(), header_bytes.data(),
		                                                                  header_bytes.size(), nonce.data(), Aes(with.aes));
	} else if (m_kind == CipherKind::ChaCha20Poly1305) {
		const auto& with = Prepare(m_receiving, header.from, round);
		wrong            = crypto_aead_chacha20poly1305_ietf_decrypt_detached(body.data(), nullptr, body.data(), body.size(), tag.data(), header_bytes.data(),
		                                                                      header_bytes.size(), nonce.data(), with.key.bytes.data());
	}
	if (wrong != 0) {
		m_refused++;
		return false;
	}
	m_newest_round = std::max(m_newest_round, round);
	return true;
}

} // namespace KytyLink
