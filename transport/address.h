#ifndef KYTYLINK_TRANSPORT_ADDRESS_H_
#define KYTYLINK_TRANSPORT_ADDRESS_H_

#include <array>
#include <cstdint>

namespace KytyLink {

enum class Family : uint8_t { None, V4, V6 };

inline constexpr uint16_t DEFAULT_PORT = 47800; // where a host waits if nothing else is said

struct Address {
	Family                  family = Family::None;
	uint16_t                port   = 0;
	uint32_t                scope  = 0;  // of a V6 address that counts on one network only: which of this machine's
	std::array<uint8_t, 16> bytes  = {}; // V4: the first four

	static Address Loopback(Family family, uint16_t port);

	// Whatever the ports are.
	[[nodiscard]] bool IsSameMachine(const Address& other) const { return family == other.family && bytes == other.bytes && scope == other.scope; }

	bool operator==(const Address&) const = default;
};

// "192.0.2.7:5000", "[2001:db8::7]:5000" or "[fe80::7%2]:5000"; whole addresses only, and names are not looked up.
bool ReadAddress(const char* text, Address& address);
// The same back.
std::array<char, 80> AddressText(const Address& address);
// The same for a player: without the port if it is DEFAULT_PORT.
std::array<char, 80> ShortAddressText(const Address& address);

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_ADDRESS_H_
