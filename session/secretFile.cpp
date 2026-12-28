#include "session/secretFile.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <span>
#include <system_error>

namespace KytyLink {

namespace {

int Digit(char c) {
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

} // namespace

bool ReadSecretFile(const std::filesystem::path& file, SessionSecret& secret, Error& error) {
	SecretBytes<KEY_BYTES * 2> text;
	Key                        key;
	secret = {};
#ifndef _WIN32
	std::error_code code;
	const auto      rights = std::filesystem::status(file, code).permissions();
	if (!code && (rights & (std::filesystem::perms::group_all | std::filesystem::perms::others_all)) != std::filesystem::perms::none) {
		error.Set("others can read the file with the secret: chmod 600");
		return false;
	}
#endif
	std::ifstream in(file, std::ios::binary);
	in.rdbuf()->pubsetbuf(nullptr, 0); // no copy of it stays in memory
	in.read(reinterpret_cast<char*>(text.bytes.data()), static_cast<std::streamsize>(text.bytes.size()));
	bool ok = in.gcount() == static_cast<std::streamsize>(text.bytes.size());
	for (size_t i = 0; ok && i < key.bytes.size(); i++) {
		const int high = Digit(static_cast<char>(text.bytes[i * 2])), low = Digit(static_cast<char>(text.bytes[i * 2 + 1]));
		ok             = high >= 0 && low >= 0;
		key.bytes[i]   = static_cast<uint8_t>(ok ? high * 16 + low : 0);
	}
	if (!ok) {
		error.Set("there is no secret in the file");
		return false;
	}
	return secret.Set(key.bytes, error);
}

} // namespace KytyLink
