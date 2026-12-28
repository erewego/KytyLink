#ifndef KYTYLINK_TRANSPORT_DATAGRAMCIPHER_H_
#define KYTYLINK_TRANSPORT_DATAGRAMCIPHER_H_

#include "protocol/datagram.h"
#include "transport/keys.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <shared_mutex>
#include <span>

namespace KytyLink {

// What makes datagrams unreadable and shows a changed one. Each side sends with a key of its own, and the nonce is the datagram's sequence
// number, which DatagramEnd uses once only. Only DatagramWay makes one, together with the DatagramEnd that counts for it, and lets nobody else have it.
//
// A key is used for 2^26 datagrams, a quarter of an hour of the largest pictures, and then the next one follows by itself: which
// one it is follows from the sequence. AES-GCM must not encrypt without end with one key (RFC 9001 allows 2^28 packets of this size).
class DatagramCipher final: public Cipher {
public:
	static constexpr uint64_t KEY_DATAGRAMS = uint64_t {1} << 26u;
	// So many forged ones may be tried (RFC 9001 for ChaCha20-Poly1305): then nothing is opened any more, and there has to be a new session.
	static constexpr uint64_t MOST_REFUSED = uint64_t {1} << 36u;

	bool Seal(const Header& header, std::span<const uint8_t, HEADER_BYTES> header_bytes, std::span<uint8_t> body, std::span<uint8_t, TAG_BYTES> tag) override;
	bool Open(const Header& header, std::span<const uint8_t, HEADER_BYTES> header_bytes, std::span<uint8_t> body,
	          std::span<const uint8_t, TAG_BYTES> tag) override;

private:
	friend class DatagramWay;

	DatagramCipher(SessionKeys keys, uint64_t key_datagrams)
	    : m_kind(keys.m_cipher), m_own(keys.m_own), m_keys(keys.m_datagrams), m_key_datagrams(std::clamp<uint64_t>(key_datagrams, 1, KEY_DATAGRAMS)) {}

	static constexpr uint64_t NO_ROUND = UINT64_MAX;

	struct RoundKey {
		uint64_t         round = NO_ROUND;
		Key              key;
		SecretBytes<512> aes; // the same, prepared
	};
	// The current one and its neighbour: datagrams overtake each other.
	using RoundKeys = std::array<RoundKey, 2>;

	RoundKey& Prepare(RoundKeys& keys, Side from, uint64_t round) const;
	bool      SealWith(const RoundKey& with, const Header& header, std::span<const uint8_t> header_bytes, std::span<uint8_t> body,
	                   std::span<uint8_t, TAG_BYTES> tag) const;

	CipherKind         m_kind;
	Side               m_own;
	std::array<Key, 2> m_keys; // by the side that sends
	uint64_t           m_key_datagrams;

	std::shared_mutex     m_sending_mutex; // alone only when the key changes
	RoundKeys             m_sending;
	RoundKeys             m_receiving;
	uint64_t              m_newest_round = 0; // that a datagram really came with
	std::atomic<uint64_t> m_refused {0};
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_DATAGRAMCIPHER_H_
