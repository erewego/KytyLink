#ifndef KYTYLINK_TRANSPORT_RECORD_H_
#define KYTYLINK_TRANSPORT_RECORD_H_

#include "protocol/bytes.h"
#include "protocol/control.h"
#include "transport/noise.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

// What goes over the connection after the handshake: two bytes that say how many follow, then those, encrypted: one byte that says what it is, and what is
// in it. For the files of this library.
namespace KytyLink::Record {

enum class Kind : uint8_t {
	Message = 0, // the caller's
	Last    = 1, // this is all: a connection that was cut has none
	Keys    = 2, // host: for datagrams, a number and 32 random bytes (keys.h)
	Here    = 3  // app: its first one, which only it can make: it shows the host that nobody is playing something recorded
};

inline constexpr size_t SIZE_BYTES  = 2;
inline constexpr size_t ADDED_BYTES = 1 + Noise::SEAL_BYTES; // to what is in it
inline constexpr size_t MAX_BYTES   = SIZE_BYTES + ADDED_BYTES + MAX_CONTROL;
inline constexpr size_t HERE_BYTES  = SIZE_BYTES + ADDED_BYTES;

// Its size, or 0. After each one the key is changed (11.3 of the specification): with what is in the memory now nobody can read what was said before.
inline size_t Seal(Noise::CipherState& cipher, Kind kind, std::span<const uint8_t> what, std::span<uint8_t> out) {
	const size_t size = what.size() + ADDED_BYTES;
	if (what.size() > MAX_CONTROL || out.size() < SIZE_BYTES + size) {
		return 0;
	}
	ByteWriter w(out);
	w.U16(static_cast<uint16_t>(size));
	w.U8(static_cast<uint8_t>(kind));
	w.Bytes(what);
	if (!cipher.EncryptWithAd({}, out.subspan(SIZE_BYTES, size - Noise::SEAL_BYTES), out.subspan(SIZE_BYTES, size))) {
		return 0;
	}
	cipher.Rekey();
	return SIZE_BYTES + size;
}

// `sealed` without the two bytes of its size; `what` lies in it afterwards.
inline bool Open(Noise::CipherState& cipher, std::span<uint8_t> sealed, Kind& kind, std::span<const uint8_t>& what) {
	if (sealed.size() < ADDED_BYTES) {
		return false;
	}
	const auto plain = sealed.first(sealed.size() - Noise::SEAL_BYTES);
	if (!cipher.DecryptWithAd({}, sealed, plain)) {
		return false;
	}
	cipher.Rekey();
	kind = static_cast<Kind>(plain[0]);
	what = plain.subspan(1);
	return true;
}

} // namespace KytyLink::Record

#endif // KYTYLINK_TRANSPORT_RECORD_H_
