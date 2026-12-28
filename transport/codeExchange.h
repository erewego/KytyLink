#ifndef KYTYLINK_TRANSPORT_CODEEXCHANGE_H_
#define KYTYLINK_TRANSPORT_CODEEXCHANGE_H_

#include "protocol/datagram.h"
#include "protocol/pairing.h"
#include "transport/cpace.h"
#include "transport/keys.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace KytyLink {

inline constexpr size_t CODE_DIGITS = 6;

using Code = SecretBytes<CODE_DIGITS + 1>; // and a zero

// A new one, each of the million as likely as the others.
Code MakeCode();
// Six digits and nothing else.
bool ReadCode(std::span<const char> text, Code& code);

// One try with one code: from the six digits on the screen of the one and the fingers in front of the other to a secret that only these two have. Without a
// socket; protocol/pairing.h says what goes over the network.
//
// What goes into CPace, and why:
// - PRS, what both know: the six digits, as ASCII.
// - sid, the number of this run: the 16 random bytes of each. Neither can make it come a second time, so nothing that was recorded fits.
// - CI, what it is about: "KytyLink pairing", then the app's Ask and the host's Shown, whole and as they were said, each with its length. So the version, which
//   of the two is which, both random numbers, how long the code is good, and the two names: the one that the player reads on the screen and the one that the
//   app has. If somebody in between changed one byte of it, the two get different keys, as with a wrong code.
//   Not in it are the addresses: behind a relay or an SSH tunnel each end sees other ones, and they prove nothing that the code does not.
//   Nor the lasting keys: they are said afterwards, inside what this makes, where nobody sees them.
// - ADa, ADb, what each says beside its share: "app" and "host". They are not sent, for each knows them. They make the two proofs differ, so that nobody gets in
//   who gives the app its own words back.
//
// The app proves first. So a stranger at the host hears nothing about his guess before he has shown it, and then only yes or no.
class CodeExchange {
public:
	CodeExchange()                               = default;
	CodeExchange(const CodeExchange&)            = delete;
	CodeExchange& operator=(const CodeExchange&) = delete;

	using AskBytes   = std::span<const uint8_t, PAIRING_ASK_BYTES>;
	using ShownBytes = std::span<const uint8_t, PAIRING_SHOWN_BYTES>;

	bool Begin(Side own, const Code& code, AskBytes ask, ShownBytes shown, PairingShare& share);
	// False: what the other end said is no share. Both ends then stop.
	bool Meet(const PairingShare& theirs);
	// Of this side. To be sent by the host only after IsRight.
	[[nodiscard]] PairingProof Proof() const { return m_own_proof; }
	// Once. False: the other end had another code, or somebody is in between.
	bool IsRight(const PairingProof& theirs);
	// For the handshake by a secret. False: before IsRight.
	bool Secret(SessionSecret& secret) const;
	void Forget();

private:
	CPace::Run                                    m_run;
	Side                                          m_own   = Side::Host;
	std::array<uint8_t, PAIRING_RANDOM_BYTES * 2> m_sid   = {};
	PairingShare                                  m_share = {};
	CPace::Isk                                    m_isk;
	PairingProof                                  m_own_proof   = {};
	PairingProof                                  m_their_proof = {}; // what it has to be
	bool                                          m_met         = false;
	bool                                          m_right       = false;
};

// A short mark of a host's lasting key, for what it calls into the network: 16 hexadecimal digits. An app knows its hosts by it before it connects; that it is
// really the one shows only the handshake.
using HostMark = std::array<char, 17>;
HostMark MarkOf(const PublicKey& key);

} // namespace KytyLink

#endif // KYTYLINK_TRANSPORT_CODEEXCHANGE_H_
