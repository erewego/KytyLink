#ifndef KYTYLINK_APP_UPDATE_RELEASE_H_
#define KYTYLINK_APP_UPDATE_RELEASE_H_

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// What a release says of itself: a short text, and the signature of whoever makes KytyLink under it. Both lie beside the packages, always under the same two names. packages/release.sh makes the text:
//
//   kytylink-release 1
//   version 0.2.0
//   package windows kytylink-0.2.0-windows.zip 4254414 <SHA-256, 64 digits>
//   package linux ...
//
// The 1 is the format's number. Lines that begin with another word are left out, so that a later version can say more without a new number; with another number nothing of it is read.
namespace KytyLink {

inline constexpr const char* RELEASE_TEXT      = "kytylink-release.txt";
inline constexpr const char* RELEASE_SIGNATURE = "kytylink-release.sig";

inline constexpr size_t   SIGNATURE_BYTES     = 64; // the file is these and nothing else
inline constexpr size_t   MOST_RELEASE_BYTES  = 4096;
inline constexpr uint64_t MOST_PACKAGE_BYTES  = uint64_t {256} << 20u;
inline constexpr size_t   RELEASE_KEY_BYTES   = 32;
inline constexpr size_t   PACKAGE_HASH_BYTES  = 32;

using ReleaseKey  = std::array<uint8_t, RELEASE_KEY_BYTES>; // the half that everybody may see
using PackageHash = std::array<uint8_t, PACKAGE_HASH_BYTES>;

// Three numbers with points between them, and compared as numbers: 0.10.0 is newer than 0.9.0.
struct AppVersion {
	std::array<uint32_t, 3> parts = {};

	auto operator<=>(const AppVersion&) const = default;
};
std::optional<AppVersion> ReadVersion(std::string_view text);
std::string               TextOf(const AppVersion& version);

enum class PackageFor : uint8_t { Windows, Linux, Frame, Quest, Count };

struct ReleasePackage {
	PackageFor  system = PackageFor::Count;
	std::string file;
	uint64_t    bytes = 0;
	PackageHash sha256 = {};
};

struct Release {
	AppVersion                  version;
	std::vector<ReleasePackage> packages;

	[[nodiscard]] const ReleasePackage* For(PackageFor system) const; // null: this release has none
};

// What a package is called, and so the only name that it may have: nothing in the text leads to another place.
std::string PackageName(PackageFor system, const AppVersion& version);

// What is signed: these words and then the text, byte for byte. So a signature for a release is good for nothing else, and one for something else is not good for a release.
std::string SignedOf(std::string_view text);
// Looked at before anything of the text is read. `keys`: one of them is enough.
bool IsSigned(std::string_view text, std::span<const uint8_t> signature, std::span<const ReleaseKey> keys);
// Of a text that is signed. Nothing: another format, or something in it is not as it has to be; then none of it counts.
std::optional<Release> ReadRelease(std::string_view text);

// 2 digits for each byte, small letters. False: that is not what it is.
bool ReadHex(std::string_view text, std::span<uint8_t> bytes);
// RELEASE_KEYS as far as there are any.
std::vector<ReleaseKey> KeysHere();

} // namespace KytyLink

#endif // KYTYLINK_APP_UPDATE_RELEASE_H_
