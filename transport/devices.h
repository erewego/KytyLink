#ifndef KYTYLINK_TRANSPORT_DEVICES_H_
#define KYTYLINK_TRANSPORT_DEVICES_H_

#include "transport/error.h"
#include "transport/keys.h"
#include "transport/noise.h"
#include "transport/ownFile.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>

namespace KytyLink {

using KeyText = std::array<char, KEY_BYTES * 2 + 1>;

KeyText TextOf(const PublicKey& key);
// False: not 64 digits, a point that is of no use as a key, or a key in another spelling than the usual one.
bool ReadKey(std::span<const char> text, PublicKey& key);

// This device's lasting key, made once and kept in a file that only this user can read (ownFile.h). Whoever has that file is this device for all that it is
// paired with. It is for the handshake and nothing else.
class DeviceKey {
public:
	bool   Make(Error& error);
	FileIs Load(const std::filesystem::path& file, Error& error);
	// Only a new file: a key that is there is never lost to another one.
	bool Store(const std::filesystem::path& file, Error& error) const;

	[[nodiscard]] bool             Is() const { return m_is; }
	[[nodiscard]] const PublicKey& Shown() const { return m_pair.shown; }

private:
	friend class Handshake;

	Noise::KeyPair m_pair;
	bool           m_is = false;
};

struct KnownDevice {
	PublicKey            key;
	std::array<char, 64> name     = {}; // for a list; the device chose it, and it proves nothing
	uint64_t             paired_s = 0;  // seconds since 1970
	uint64_t             seen_s   = 0;  // when it was last connected, or paired
};

// Those that are paired with this one. It locks nothing: one thread at a time.
class KnownDevices {
public:
	static constexpr size_t MAX = 64;

	// A file with one wrong line is not read at all, and then nobody is known.
	FileIs Load(const std::filesystem::path& file, Error& error);
	// In place of the one that was there, whole or not at all.
	bool Store(const std::filesystem::path& file, Error& error) const;

	// One that is there already gets the new name and dates. The name is cut to its room and what could change a list's look left out.
	bool Add(const PublicKey& key, std::span<const char> name, uint64_t paired_s, Error& error);
	// It was there at that time. False: it is not on the list.
	bool Seen(const PublicKey& key, uint64_t seen_s);
	// Its next connection is refused. One that is there now is the caller's to end (ControlWay::Device).
	bool Remove(const PublicKey& key);

	[[nodiscard]] const KnownDevice*           Find(const PublicKey& key) const;
	[[nodiscard]] std::span<const KnownDevice> All() const { return std::span(m_devices).first(m_count); }

private:
	std::array<KnownDevice, MAX> m_devices;
	size_t                       m_count = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_DEVICES_H_
