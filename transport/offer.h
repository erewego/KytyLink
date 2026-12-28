#ifndef KYTYLINK_TRANSPORT_OFFER_H_
#define KYTYLINK_TRANSPORT_OFFER_H_

#include "transport/keys.h"

#include <cstddef>
#include <cstdint>
#include <span>

// What is in an offer of keys and in a share (keys.h). For the files of this library.
namespace KytyLink {

struct Offer {
	static constexpr uint32_t MAGIC            = 0x464f4c4bu; // "KLOF"
	static constexpr size_t   CONNECTION_BYTES = 64;          // Noise's hash of the handshake: no two connections have the same

	CipherKind cipher = CipherKind::None; // of one that was not right
	uint64_t   number = 0;                // of these keys, from 1

	static Offer Read(std::span<const uint8_t> bytes);
	void         Write(std::span<uint8_t, OFFER_BYTES> out, std::span<const uint8_t, CONNECTION_BYTES> connection) const;
};

struct Share {
	static constexpr uint32_t MAGIC = 0x48534c4bu; // "KLSH"

	uint32_t session = 0; // of the keys that were made
	uint64_t number  = 0;
	Key      random;

	static bool Read(std::span<const uint8_t> bytes, Share& share);
	static void Write(std::span<uint8_t> out, uint32_t session, uint64_t number, const Key& random);
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_OFFER_H_
