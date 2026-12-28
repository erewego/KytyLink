#ifndef KYTYLINK_SESSION_KNOWNSYSTEMS_H_
#define KYTYLINK_SESSION_KNOWNSYSTEMS_H_

#include "transport/address.h"
#include "transport/devices.h"
#include "transport/error.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>

namespace KytyLink {

// The hosts that this device is paired with, in the app's own folder: its key, their keys and names in a list like the host's (devices.h), and in a file apart
// where each was last, and where it did not let this device in. That one changes with the network and may be lost: then they have to be found, or their address
// typed.
class KnownSystems {
public:
	// Makes the key when there is none. False: a file is there and of no use, and nothing is changed about it.
	bool Load(const std::filesystem::path& folder, Error& error);

	[[nodiscard]] const DeviceKey&             Own() const { return m_own; }
	[[nodiscard]] std::span<const KnownDevice> All() const { return m_systems.All(); }
	[[nodiscard]] const KnownDevice*           Find(const PublicKey& system) const { return m_systems.Find(system); }
	[[nodiscard]] Address                      PlaceOf(const PublicKey& system) const; // Family::None: not known

	// Where somebody hung up on this device who should have been it, or it said there that the two are not paired any more. Family::None: that is not so.
	[[nodiscard]] Address RefusedAt(const PublicKey& system) const;

	// In place of `instead`, if that is there. False: it could not be stored, and all is as before.
	bool Add(const PublicKey& system, std::span<const char> name, const Address& at, uint64_t paired_s, const PublicKey* instead, Error& error);
	void Remove(const PublicKey& system);
	void IsAt(const PublicKey& system, const Address& at); // the two were connected there, so it does let this device in
	void Refused(const PublicKey& system, const Address& at); // Family::None: that counts no more
	void Seen(const PublicKey& system, uint64_t seen_s);

private:
	struct Place {
		PublicKey system;
		Address   at;
		Address   refused; // there
	};
	Place* FindPlace(const PublicKey& system);
	void   FreePlace(const PublicKey& system);
	void   StorePlaces() const;

	std::filesystem::path                m_folder;
	DeviceKey                            m_own;
	KnownDevices                         m_systems;
	std::array<Place, KnownDevices::MAX> m_places; // one with no address is free
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_KNOWNSYSTEMS_H_
