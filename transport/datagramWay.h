#ifndef KYTYLINK_TRANSPORT_DATAGRAMWAY_H_
#define KYTYLINK_TRANSPORT_DATAGRAMWAY_H_

#include "protocol/datagram.h"
#include "transport/datagramCipher.h"
#include "transport/keys.h"

#include <cstdint>
#include <utility>

namespace KytyLink {

// The way for datagrams of one set of keys: the cipher and the count that its nonces come from, in one object, and neither can be had without the
// other. It takes the keys and gives them to nobody, so a second one, or a count that begins again, needs other keys: ControlWay::TakeKeys.
//
// It knows no socket. When only the socket or the address changes, it stays, and goes on counting.
class DatagramWay {
public:
	// `key_datagrams`: fewer than usual for a test of what happens when the key changes; the same at both ends.
	explicit DatagramWay(SessionKeys keys, uint64_t key_datagrams = DatagramCipher::KEY_DATAGRAMS)
	    : m_session(keys.Session()), m_cipher(std::move(keys), key_datagrams), m_end(m_session, m_cipher.m_own, m_cipher) {}
	DatagramWay(const DatagramWay&)            = delete;
	DatagramWay& operator=(const DatagramWay&) = delete;

	// Everything is sealed and opened here. Without keys it does neither.
	[[nodiscard]] DatagramEnd& End() { return m_end; }

	[[nodiscard]] uint32_t   Session() const { return m_session; }
	[[nodiscard]] Side       Own() const { return m_cipher.m_own; }
	[[nodiscard]] CipherKind Cipher() const { return m_cipher.m_kind; }
	[[nodiscard]] uint64_t   Refused() const { return m_cipher.m_refused; } // forged or changed ones

private:
	uint32_t       m_session;
	DatagramCipher m_cipher;
	DatagramEnd    m_end;
};

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_DATAGRAMWAY_H_
