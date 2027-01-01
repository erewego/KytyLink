#ifndef KYTYLINK_TOOLS_RELEASESIGNING_H_
#define KYTYLINK_TOOLS_RELEASESIGNING_H_

#include "app/update/release.h"
#include "transport/keys.h"

#include <sodium.h>

#include <array>
#include <cstdint>
#include <string_view>

// The half of it that no app has: for release-key.cpp, and for tests with keys that they make up.
namespace KytyLink {

// Ed25519 makes the whole pair from these 32 bytes.
using ReleaseSeed = Key;

inline ReleaseKey KeyOfSeed(const ReleaseSeed& seed) {
	ReleaseKey                               shown;
	SecretBytes<crypto_sign_SECRETKEYBYTES> secret;
	crypto_sign_seed_keypair(shown.data(), secret.bytes.data(), seed.bytes.data());
	return shown;
}

inline std::array<uint8_t, SIGNATURE_BYTES> SignRelease(std::string_view text, const ReleaseSeed& seed) {
	ReleaseKey                               shown;
	SecretBytes<crypto_sign_SECRETKEYBYTES> secret;
	std::array<uint8_t, SIGNATURE_BYTES>     signature;
	const auto                               all = SignedOf(text);
	crypto_sign_seed_keypair(shown.data(), secret.bytes.data(), seed.bytes.data());
	crypto_sign_detached(signature.data(), nullptr, reinterpret_cast<const unsigned char*>(all.data()), all.size(), secret.bytes.data());
	return signature;
}

} // namespace KytyLink

#endif // KYTYLINK_TOOLS_RELEASESIGNING_H_
