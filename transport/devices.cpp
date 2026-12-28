#include "transport/devices.h"

#include "protocol/text.h"

#include <algorithm>
#include <cstdio>
#include <sodium.h>
#include <string_view>

namespace KytyLink {

namespace {

constexpr std::string_view KEY_HEAD     = "KytyLink key 1\n";
constexpr std::string_view DEVICES_HEAD = "KytyLink devices 1\n";
constexpr std::string_view DEVICES_END  = "end\n"; // a file that was cut off has none

constexpr size_t KEY_FILE_BYTES    = KEY_HEAD.size() + 2 * (KEY_BYTES * 2 + 1);
constexpr size_t MOST_DIGITS       = 20;
constexpr size_t DEVICE_LINE_BYTES = KEY_BYTES * 2 + 1 + 2 * (MOST_DIGITS + 1) + sizeof(KnownDevice::name);
constexpr size_t DEVICES_BYTES     = DEVICES_HEAD.size() + KnownDevices::MAX * DEVICE_LINE_BYTES + DEVICES_END.size();

bool ReadHex(std::string_view text, std::span<uint8_t> out) {
	size_t      size = 0;
	const char* end  = nullptr;
	return text.size() == out.size() * 2 && sodium_hex2bin(out.data(), out.size(), text.data(), text.size(), nullptr, &size, &end) == 0 && size == out.size() &&
	       end == text.data() + text.size();
}

// `to` has room for the zero as well.
void WriteHex(std::span<const uint8_t> bytes, std::span<char> to) {
	sodium_bin2hex(to.data(), to.size(), bytes.data(), bytes.size());
}

std::string_view TakeUntil(std::string_view& text, char end) {
	const size_t at   = text.find(end);
	const auto   part = text.substr(0, at);
	text              = at == std::string_view::npos ? std::string_view {} : text.substr(at + 1);
	return part;
}

// The curve takes 2^255 - 19 and more for the number that is left after dividing by that, and does not look at the last bit: so one key could be written in
// several ways and one device be on the list twice, and stay there when it is removed once. Only the least counts here, which is what everybody makes. And a
// point for which the result is always the same is nobody's key.
bool IsKey(const PublicKey& key) {
	std::array<uint8_t, KEY_BYTES> prime;
	prime.fill(0xff);
	prime.front() = 0xed;
	prime.back()  = 0x7f;
	if (sodium_compare(key.bytes.data(), prime.data(), prime.size()) >= 0) { // the lowest byte is the first
		return false;
	}
	const auto some = Noise::KeyPair::Generate();
	Key        ignored;
	return Noise::Dh(some.secret, key, ignored);
}

// Up to the next space, which goes too. False: no number, or a greater one than any time that there is.
bool TakeNumber(std::string_view& text, uint64_t& number) {
	const auto digits = TakeUntil(text, ' ');
	number            = 0;
	for (const char c: digits) {
		if (c < '0' || c > '9') {
			return false;
		}
		number = number * 10 + static_cast<uint64_t>(c - '0');
	}
	return !digits.empty() && digits.size() < MOST_DIGITS;
}

std::string_view View(std::span<const uint8_t> bytes) {
	return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

std::span<const uint8_t> BytesOf(std::span<const char> text) {
	return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
}

} // namespace

KeyText TextOf(const PublicKey& key) {
	KeyText text = {};
	WriteHex(key.bytes, text);
	return text;
}

bool ReadKey(std::span<const char> text, PublicKey& key) {
	Error ignored;
	key = {};
	if (!CryptoReady(ignored) || !ReadHex({text.data(), text.size()}, key.bytes) || !IsKey(key)) {
		key = {};
		return false;
	}
	return true;
}

bool DeviceKey::Make(Error& error) {
	m_is = CryptoReady(error);
	if (m_is) {
		m_pair = Noise::KeyPair::Generate();
	}
	return m_is;
}

FileIs DeviceKey::Load(const std::filesystem::path& file, Error& error) {
	SecretBytes<KEY_FILE_BYTES> bytes;
	size_t                      size = 0;
	m_is                             = false;
	if (!CryptoReady(error)) {
		return FileIs::Unusable;
	}
	if (const auto is = ReadOwnFile(file, bytes.bytes, size, error); is != FileIs::Read) {
		return is;
	}
	auto       text = View(std::span(bytes.bytes).first(size));
	const bool ours = text.starts_with(KEY_HEAD);
	text.remove_prefix(ours ? KEY_HEAD.size() : text.size());
	Key        secret;
	PublicKey  shown;
	const bool whole = size == bytes.bytes.size() && ReadHex(TakeUntil(text, '\n'), secret.bytes) && ReadHex(TakeUntil(text, '\n'), shown.bytes);
	m_pair           = whole ? Noise::KeyPair::From(secret) : Noise::KeyPair {};
	m_is             = whole && m_pair.shown == shown; // the second is there for this: a damaged first one would be another key
	if (!m_is) {
		m_pair = {};
		error.Set("the file with this device's key is damaged");
		return FileIs::Unusable;
	}
	return FileIs::Read;
}

bool DeviceKey::Store(const std::filesystem::path& file, Error& error) const {
	SecretBytes<KEY_FILE_BYTES + 1> text; // and a zero
	if (!m_is) {
		error.Set("there is no key to store");
		return false;
	}
	const auto chars = std::span(reinterpret_cast<char*>(text.bytes.data()), text.bytes.size());
	size_t     at    = KEY_HEAD.copy(chars.data(), chars.size());
	for (const auto& half: {std::span<const uint8_t>(m_pair.secret.bytes), std::span<const uint8_t>(m_pair.shown.bytes)}) {
		WriteHex(half, chars.subspan(at));
		at += KEY_BYTES * 2;
		chars[at++] = '\n';
	}
	return WriteOwnFile(file, std::span(text.bytes).first(at), false, error);
}

FileIs KnownDevices::Load(const std::filesystem::path& file, Error& error) {
	std::array<uint8_t, DEVICES_BYTES> bytes;
	size_t                             size = 0;
	m_count                                 = 0;
	if (!CryptoReady(error)) {
		return FileIs::Unusable;
	}
	if (const auto is = ReadOwnFile(file, bytes, size, error); is != FileIs::Read) {
		return is;
	}
	auto text = View(std::span(bytes).first(size));
	bool ok   = text.starts_with(DEVICES_HEAD) && text.ends_with(DEVICES_END);
	if (ok) {
		text.remove_prefix(DEVICES_HEAD.size());
		text.remove_suffix(std::min(DEVICES_END.size(), text.size()));
	}
	KnownDevices read;
	while (ok && !text.empty()) {
		auto      line = TakeUntil(text, '\n'); // "KEY PAIRED SEEN NAME"
		PublicKey key;
		uint64_t  paired_s = 0, seen_s = 0;
		ok = ReadKey(TakeUntil(line, ' '), key) && TakeNumber(line, paired_s) && TakeNumber(line, seen_s) && read.Find(key) == nullptr &&
		     read.Add(key, line, paired_s, error) && read.Seen(key, seen_s);
	}
	if (!ok) {
		error.Set("the list of paired devices is damaged");
		return FileIs::Unusable;
	}
	*this = read;
	return FileIs::Read;
}

bool KnownDevices::Store(const std::filesystem::path& file, Error& error) const {
	std::array<char, DEVICES_BYTES + 1> text;
	size_t                              at = DEVICES_HEAD.copy(text.data(), text.size());
	for (const auto& device: All()) {
		const int size = std::snprintf(text.data() + at, text.size() - at, "%s %llu %llu %s\n", TextOf(device.key).data(),
		                               static_cast<unsigned long long>(device.paired_s), static_cast<unsigned long long>(device.seen_s), device.name.data());
		at += static_cast<size_t>(std::max(size, 0));
	}
	at += DEVICES_END.copy(text.data() + at, text.size() - at);
	return WriteOwnFile(file, BytesOf(std::span(text).first(at)), true, error);
}

bool KnownDevices::Add(const PublicKey& key, std::span<const char> name, uint64_t paired_s, Error& error) {
	if (!CryptoReady(error)) {
		return false;
	}
	if (!IsKey(key)) {
		error.Set("that is no device's key");
		return false;
	}
	size_t at = 0;
	while (at < m_count && !(m_devices[at].key == key)) {
		at++;
	}
	if (at == MAX) {
		error.Set("there are too many paired devices: remove one first");
		return false;
	}
	m_count               = std::max(m_count, at + 1);
	m_devices[at].key      = key;
	m_devices[at].paired_s = paired_s;
	m_devices[at].seen_s   = paired_s;
	PlainText(BytesOf(name), m_devices[at].name);
	return true;
}

bool KnownDevices::Seen(const PublicKey& key, uint64_t seen_s) {
	for (auto& device: std::span(m_devices).first(m_count)) {
		if (device.key == key) {
			device.seen_s = seen_s;
			return true;
		}
	}
	return false;
}

bool KnownDevices::Remove(const PublicKey& key) {
	const auto end = m_devices.begin() + static_cast<std::ptrdiff_t>(m_count);
	const auto at  = std::find_if(m_devices.begin(), end, [&](const KnownDevice& d) { return d.key == key; });
	if (at == end) {
		return false;
	}
	std::copy(at + 1, end, at); // the others keep their order
	m_devices[--m_count] = {};
	return true;
}

const KnownDevice* KnownDevices::Find(const PublicKey& key) const {
	const KnownDevice* found = nullptr;
	for (const auto& device: All()) { // all of them, whichever it is
		found = device.key == key ? &device : found;
	}
	return found;
}

} // namespace KytyLink
