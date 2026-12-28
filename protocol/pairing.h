#ifndef KYTYLINK_PROTOCOL_PAIRING_H_
#define KYTYLINK_PROTOCOL_PAIRING_H_

#include "protocol/datagram.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// What two ends say that do not know each other yet, on the port of all connections:
//
//   app   Ask                      its name and 16 random bytes
//   host  Shown                    a code is on the screen: 16 random bytes and the host's name. Or NotNow, and that is all
//         ...                      the player types it; meanwhile the host may say Over
//   app   Share                    CPace (transport/cpace.h)
//   host  Share
//   app   Proof                    that it had the right code
//   host  Proof, or Wrong
//
// Then the handshake by a secret, which both have now, and inside it each says its lasting key and name: a Card, as a message like all others. The app
// comes first. The host has stored the app before it answers, so an app that has the host's card is known there.
//
// All but the card anyone can read who listens. Each has one size, known from its first byte, and what is of another size or kind ends it.
namespace KytyLink {

inline constexpr size_t PAIRING_RANDOM_BYTES = 16;
inline constexpr size_t PAIRING_SHARE_BYTES  = 32;
inline constexpr size_t PAIRING_PROOF_BYTES  = 64;
inline constexpr size_t PAIRING_KEY_BYTES    = 32;
inline constexpr size_t PAIRING_NAME_BYTES   = 64; // with zeros behind it, one at least: so its length does not show

using PairingRandom = std::array<uint8_t, PAIRING_RANDOM_BYTES>;
using PairingShare  = std::array<uint8_t, PAIRING_SHARE_BYTES>;
using PairingProof  = std::array<uint8_t, PAIRING_PROOF_BYTES>;
using PairingName   = std::array<char, PAIRING_NAME_BYTES>;

// The first byte. That of an Ask is the version, as in every first message (Handshake).
enum class PairingKind : uint8_t {
	Shown  = 1, // host
	NotNow = 2, // host: no code is shown
	Over   = 3, // host: the code is gone and was not tried
	Share  = 4, // each
	Proof  = 5, // each
	Wrong  = 6  // host: that was not the code
};

enum class NotNow : uint8_t {
	Busy  = 1, // another device's code is on the screen
	Later = 2, // this device has asked a short while ago, or somebody else just now, or others wait before it: it is to ask again then, and keeps its place
	Shut  = 3  // this device has typed too many wrong codes
};

enum class PairingOver : uint8_t {
	TooLate    = 1,
	TurnedAway = 2, // the player at the host does not want it
	Closed     = 3  // the host pairs with nobody any more
};

inline constexpr size_t PAIRING_ASK_BYTES   = 2 + PAIRING_RANDOM_BYTES + PAIRING_NAME_BYTES;
inline constexpr size_t PAIRING_SHOWN_BYTES = 1 + PAIRING_RANDOM_BYTES + 2 + PAIRING_NAME_BYTES;
inline constexpr size_t MOST_PAIRING_BYTES  = PAIRING_SHOWN_BYTES; // of those with a kind

// How long a message is that begins with this byte; 0: that side does not say such a one.
size_t PairingBytes(Side from, uint8_t kind);

struct PairingAsk {
	PairingRandom random = {};
	PairingName   name   = {}; // of the device, for the screen of the host. Whatever a stranger puts there: only plain text comes out
};
void       WritePairingAsk(const PairingAsk& ask, uint8_t version, uint8_t way, std::span<uint8_t, PAIRING_ASK_BYTES> out);
PairingAsk ReadPairingAsk(std::span<const uint8_t, PAIRING_ASK_BYTES> in);

// The others: one struct for all, of which each kind has its part. What is written, or 0. False: another size, or something in it that cannot be.
struct PairingMessage {
	PairingKind   kind    = PairingKind::NotNow;
	PairingRandom random  = {}; // Shown
	PairingName   name    = {}; // Shown
	uint16_t      seconds = 0;  // Shown: so long it is good. NotNow, Wrong: so long there is no other one for this device
	uint8_t       why     = 0;  // NotNow, Over
	PairingShare  share   = {};
	PairingProof  proof   = {};
};
size_t WritePairing(Side from, const PairingMessage& message, std::span<uint8_t> out);
bool   ReadPairing(Side from, std::span<const uint8_t> in, PairingMessage& message);

struct PairingCard {
	std::array<uint8_t, PAIRING_KEY_BYTES> key  = {}; // the lasting one, the half that others may see
	PairingName                            name = {};
};
size_t WriteCard(const PairingCard& card, std::span<uint8_t> out);
bool   ReadCard(std::span<const uint8_t> message, PairingCard& card);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_PAIRING_H_
