// The key that KytyLink's releases are signed with. For whoever makes them; no package has it, and nothing here goes over a network. docs/SECURITY.md, "The keys of the releases".
//
//   release_key make KEYFILE                a new pair, its secret half into a file that is not there yet; says the line for app/update/releaseKeys.h
//   release_key show KEYFILE                that line once more
//   release_key sign KEYFILE TEXT SIGNATURE signs kytylink-release.txt
//   release_key check TEXT SIGNATURE [KEY]  as the app does it: with the keys in app/update/releaseKeys.h, or with that one, and then whether the text can be read
#include "app/update/release.h"
#include "app/update/releaseKeys.h"
#include "tools/releaseSigning.h"
#include "transport/error.h"
#include "transport/ownFile.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <sddl.h>
#else
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#endif

using namespace KytyLink;

namespace {

constexpr std::string_view FIRST_LINE = "KytyLink's secret key for releases. Whoever has it can make an update that every KytyLink installs: give it to nobody, and keep a copy where no computer is.\n";

std::string Hex(std::span<const uint8_t> bytes) {
	constexpr char DIGITS[] = "0123456789abcdef";
	std::string    text;
	for (const uint8_t byte: bytes) {
		text += DIGITS[byte >> 4u];
		text += DIGITS[byte & 15u];
	}
	return text;
}

int Fail(const std::string& why) {
	std::fprintf(stderr, "%s\n", why.c_str());
	return 1;
}

// A new file that its owner can read and nobody else, from its first moment on.
#ifdef _WIN32
bool WriteSecret(const std::filesystem::path& file, std::string_view text, std::string& why) {
	// For this user alone, and nothing of the folder's rights (P). By his number and not as "the owner": what an administrator's shell makes belongs to all administrators.
	HANDLE               self  = nullptr;
	DWORD                size  = 0;
	std::vector<uint8_t> about(1024);
	wchar_t*             user   = nullptr;
	PSECURITY_DESCRIPTOR rights = nullptr;
	const bool           known  = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &self) != 0 && GetTokenInformation(self, TokenUser, about.data(), static_cast<DWORD>(about.size()), &size) != 0 &&
	                   ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(about.data())->User.Sid, &user) != 0 &&
	                   ConvertStringSecurityDescriptorToSecurityDescriptorW((L"D:P(A;;FA;;;" + std::wstring(user) + L")").c_str(), SDDL_REVISION_1, &rights, nullptr) != 0;
	why = known ? "" : "error " + std::to_string(GetLastError());
	self != nullptr ? CloseHandle(self) : 0;
	LocalFree(user);
	if (!known) {
		return false;
	}
	SECURITY_ATTRIBUTES with = {sizeof(with), rights, FALSE};
	const HANDLE        out  = CreateFileW(file.c_str(), GENERIC_WRITE, 0, &with, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	DWORD               done = 0;
	const bool          good = out != INVALID_HANDLE_VALUE && WriteFile(out, text.data(), static_cast<DWORD>(text.size()), &done, nullptr) != 0 && done == text.size() && FlushFileBuffers(out) != 0;
	why                      = good ? "" : GetLastError() == ERROR_FILE_EXISTS ? "it is there already, and a key is never written over" : "error " + std::to_string(GetLastError());
	out != INVALID_HANDLE_VALUE ? CloseHandle(out) : 0;
	LocalFree(rights);
	return good;
}
#else
bool WriteSecret(const std::filesystem::path& file, std::string_view text, std::string& why) {
	const int out = open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
	if (out < 0) {
		why = errno == EEXIST ? "it is there already, and a key is never written over" : std::strerror(errno);
		return false;
	}
	const bool good = write(out, text.data(), text.size()) == static_cast<ssize_t>(text.size()) && fsync(out) == 0;
	why             = good ? "" : std::strerror(errno);
	close(out);
	return good;
}
#endif

// The file has one line for who finds it and one with the digits. On Linux only when nobody else can read it (ownFile.h).
bool ReadSecret(const std::filesystem::path& file, ReleaseSeed& seed, std::string& why) {
	SecretBytes<512> bytes;
	size_t           size = 0;
	Error            error;
	if (const auto is = ReadOwnFile(file, bytes.bytes, size, error); is != FileIs::Read) {
		why = is == FileIs::NotThere ? "there is no such file" : error.Text();
		return false;
	}
	auto text = std::string_view(reinterpret_cast<const char*>(bytes.bytes.data()), size);
	text.remove_prefix(std::min(text.find('\n') + 1, text.size()));
	why = "that is no key file";
	return text.ends_with('\n') && ReadHex(text.substr(0, text.size() - 1), seed.bytes);
}

bool ReadAll(const char* file, std::string& bytes) {
	std::ifstream in(file, std::ios::binary);
	bytes.assign(std::istreambuf_iterator<char>(in), {});
	return in.good() || in.eof();
}

int SayKey(const ReleaseSeed& seed) {
	std::printf("For RELEASE_KEYS in app/update/releaseKeys.h, this half is no secret:\n\t\"%s\",\n", Hex(KeyOfSeed(seed)).c_str());
	return 0;
}

int Make(const char* file) {
	ReleaseSeed seed;
	randombytes_buf(seed.bytes.data(), seed.bytes.size());
	std::string text = std::string(FIRST_LINE) + Hex(seed.bytes) + "\n";
	std::string why;
	const bool  done = WriteSecret(file, text, why);
	Wipe({reinterpret_cast<uint8_t*>(text.data()), text.size()});
	return done ? SayKey(seed) : Fail(std::string(file) + ": " + why);
}

int Sign(const char* key, const char* text, const char* signature) {
	ReleaseSeed seed;
	std::string bytes, why;
	if (!ReadSecret(key, seed, why)) {
		return Fail(std::string(key) + ": " + why);
	}
	if (!ReadAll(text, bytes) || !ReadRelease(bytes)) { // what no app could read is not signed
		return Fail(std::string(text) + ": not a release's text");
	}
	const auto signs = SignRelease(bytes, seed);
	std::ofstream out(signature, std::ios::binary | std::ios::trunc);
	out.write(reinterpret_cast<const char*>(signs.data()), static_cast<std::streamsize>(signs.size()));
	out.close();
	return out ? 0 : Fail(std::string(signature) + ": cannot be written");
}

int CheckText(const char* text, const char* signature, const char* key) {
	auto keys = KeysHere();
	if (key != nullptr) {
		keys.assign(1, {});
		if (!ReadHex(key, keys[0])) {
			return Fail("a key has 64 digits");
		}
	}
	if (keys.empty()) {
		return Fail("app/update/releaseKeys.h has no key: no app would take it");
	}
	std::string bytes, signs;
	if (!ReadAll(text, bytes) || !ReadAll(signature, signs) || !IsSigned(bytes, {reinterpret_cast<const uint8_t*>(signs.data()), signs.size()}, keys)) {
		return Fail("NOT SIGNED by " + std::string(key != nullptr ? "that key" : "a key that this version of the app knows"));
	}
	const auto release = ReadRelease(bytes);
	if (!release) {
		return Fail("signed, but not to be read");
	}
	std::printf("signed: KytyLink %s, %zu packages\n", TextOf(release->version).c_str(), release->packages.size());
	return 0;
}

} // namespace

int main(int argc, char** argv) {
	const std::string_view does = argc > 1 ? argv[1] : "";
	if (Error error; !CryptoReady(error)) {
		return Fail(error.Text());
	}
	if (does == "make" && argc == 3) {
		return Make(argv[2]);
	}
	if (does == "show" && argc == 3) {
		ReleaseSeed seed;
		std::string why;
		return ReadSecret(argv[2], seed, why) ? SayKey(seed) : Fail(std::string(argv[2]) + ": " + why);
	}
	if (does == "sign" && argc == 5) {
		return Sign(argv[2], argv[3], argv[4]);
	}
	if (does == "check" && (argc == 4 || argc == 5)) {
		return CheckText(argv[2], argv[3], argc == 5 ? argv[4] : nullptr);
	}
	std::printf("release_key make KEYFILE | show KEYFILE | sign KEYFILE TEXT SIGNATURE | check TEXT SIGNATURE [KEY]\n");
	return 2;
}
