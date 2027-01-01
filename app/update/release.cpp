#include "app/update/release.h"

#include "app/update/releaseKeys.h"
#include "transport/error.h"
#include "transport/keys.h"

#include <sodium.h>

#include <algorithm>
#include <charconv>

namespace KytyLink {

static_assert(SIGNATURE_BYTES == crypto_sign_BYTES && RELEASE_KEY_BYTES == crypto_sign_PUBLICKEYBYTES && PACKAGE_HASH_BYTES == crypto_hash_sha256_BYTES);

namespace {

constexpr std::string_view FIRST_LINE = "kytylink-release 1";
constexpr std::string_view SIGNED_FOR = "KytyLink release text, signed for its updater\n";
constexpr size_t           MOST_LINE  = 256;

struct Name {
	std::string_view word;
	std::string_view ending;
};
constexpr std::array<Name, static_cast<size_t>(PackageFor::Count)> NAMES = {{{"windows", "-windows.zip"}, {"linux", "-linux-x86_64.AppImage"}, {"frame", "-frame.tar.gz"}, {"quest", "-quest.apk"}}};

// Digits alone, and no zero before others: each number has one spelling.
template <typename T>
bool ReadNumber(std::string_view text, T& number) {
	if (text.empty() || (text.size() > 1 && text[0] == '0') || text.find_first_not_of("0123456789") != std::string_view::npos) {
		return false;
	}
	const auto read = std::from_chars(text.data(), text.data() + text.size(), number);
	return read.ec == std::errc() && read.ptr == text.data() + text.size();
}

// Up to the next blank; exactly one blank lies between two words.
std::string_view NextWord(std::string_view& line) {
	const size_t end  = std::min(line.find(' '), line.size());
	const auto   word = line.substr(0, end);
	line.remove_prefix(std::min(end + 1, line.size()));
	return word;
}

bool ReadPackage(std::string_view line, const Release& release, ReleasePackage& package) {
	const auto word = NextWord(line);
	const auto at   = std::ranges::find(NAMES, word, &Name::word);
	if (at == NAMES.end()) {
		return !word.empty(); // for a system that this version does not know: PackageFor::Count
	}
	const auto system = static_cast<PackageFor>(at - NAMES.begin());
	package.file      = NextWord(line);
	if (release.For(system) != nullptr || package.file != PackageName(system, release.version) || !ReadNumber(NextWord(line), package.bytes) || package.bytes == 0 || package.bytes > MOST_PACKAGE_BYTES ||
	    !ReadHex(line, package.sha256)) {
		return false;
	}
	package.system = system;
	return true;
}

} // namespace

std::optional<AppVersion> ReadVersion(std::string_view text) {
	AppVersion version;
	for (size_t i = 0; i < version.parts.size(); i++) {
		const size_t end = i + 1 < version.parts.size() ? text.find('.') : text.size();
		if (end == std::string_view::npos || !ReadNumber(text.substr(0, end), version.parts[i])) {
			return std::nullopt;
		}
		text.remove_prefix(std::min(end + 1, text.size()));
	}
	return version;
}

std::string TextOf(const AppVersion& version) {
	return std::to_string(version.parts[0]) + "." + std::to_string(version.parts[1]) + "." + std::to_string(version.parts[2]);
}

const ReleasePackage* Release::For(PackageFor system) const {
	const auto at = std::ranges::find(packages, system, &ReleasePackage::system);
	return at != packages.end() ? &*at : nullptr;
}

std::string PackageName(PackageFor system, const AppVersion& version) {
	return "kytylink-" + TextOf(version) + std::string(NAMES[static_cast<size_t>(system)].ending);
}

std::string SignedOf(std::string_view text) {
	return std::string(SIGNED_FOR) + std::string(text);
}

bool IsSigned(std::string_view text, std::span<const uint8_t> signature, std::span<const ReleaseKey> keys) {
	Error error;
	if (signature.size() != SIGNATURE_BYTES || text.size() > MOST_RELEASE_BYTES || !CryptoReady(error)) {
		return false;
	}
	const auto all   = SignedOf(text);
	const auto bytes = reinterpret_cast<const unsigned char*>(all.data());
	return std::ranges::any_of(keys, [&](const ReleaseKey& key) { return crypto_sign_verify_detached(signature.data(), bytes, all.size(), key.data()) == 0; });
}

std::optional<Release> ReadRelease(std::string_view text) {
	if (text.size() > MOST_RELEASE_BYTES || !text.ends_with('\n') || std::ranges::any_of(text, [](char c) { return c != '\n' && (c < ' ' || c > '~'); })) {
		return std::nullopt;
	}
	Release release;
	bool    has_version = false;
	for (size_t number = 0; !text.empty(); number++) {
		auto line = text.substr(0, text.find('\n'));
		text.remove_prefix(line.size() + 1);
		if (line.size() > MOST_LINE) {
			return std::nullopt;
		}
		if (number == 0) {
			if (line != FIRST_LINE) {
				return std::nullopt;
			}
			continue;
		}
		const auto word = NextWord(line);
		if (word == "version") {
			const auto version = ReadVersion(line);
			if (has_version || !version) {
				return std::nullopt;
			}
			release.version = *version;
			has_version     = true;
		} else if (word == "package") { // after the version, which is in its name
			ReleasePackage package;
			if (!has_version || !ReadPackage(line, release, package)) {
				return std::nullopt;
			}
			if (package.system != PackageFor::Count) {
				release.packages.push_back(std::move(package));
			}
		}
	}
	return has_version ? std::optional(std::move(release)) : std::nullopt;
}

bool ReadHex(std::string_view text, std::span<uint8_t> bytes) {
	if (text.size() != bytes.size() * 2 || text.find_first_not_of("0123456789abcdef") != std::string_view::npos) {
		return false;
	}
	for (size_t i = 0; i < bytes.size(); i++) {
		std::from_chars(text.data() + 2 * i, text.data() + 2 * i + 2, bytes[i], 16);
	}
	return true;
}

std::vector<ReleaseKey> KeysHere() {
	std::vector<ReleaseKey> keys;
	for (const auto text: RELEASE_KEYS) {
		if (ReleaseKey key; ReadHex(text, key)) { // (an empty one is none)
			keys.push_back(key);
		}
	}
	return keys;
}

} // namespace KytyLink
