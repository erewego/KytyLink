#ifndef KYTYLINK_TESTS_PASS_THROUGH_CIPHER_H_
#define KYTYLINK_TESTS_PASS_THROUGH_CIPHER_H_

#include "protocol/datagram.h"

#include <algorithm>

// Protects nothing: the tag is zeros. Not a part of the library, so that nobody can ship it by mistake.
class PassThroughCipher final: public KytyLink::Cipher {
public:
	bool Seal(const KytyLink::Header& /*header*/, std::span<const uint8_t, KytyLink::HEADER_BYTES> /*header_bytes*/, std::span<uint8_t> /*body*/,
	          std::span<uint8_t, KytyLink::TAG_BYTES> tag) override {
		std::fill(tag.begin(), tag.end(), uint8_t {0});
		return true;
	}
	bool Open(const KytyLink::Header& /*header*/, std::span<const uint8_t, KytyLink::HEADER_BYTES> /*header_bytes*/, std::span<uint8_t> /*body*/,
	          std::span<const uint8_t, KytyLink::TAG_BYTES> tag) override {
		return std::all_of(tag.begin(), tag.end(), [](uint8_t b) { return b == 0; });
	}
};

#endif // KYTYLINK_TESTS_PASS_THROUGH_CIPHER_H_
