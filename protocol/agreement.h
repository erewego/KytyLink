#ifndef KYTYLINK_PROTOCOL_AGREEMENT_H_
#define KYTYLINK_PROTOCOL_AGREEMENT_H_

#include "protocol/control.h"
#include "protocol/pictureFacts.h"
#include "protocol/pictureMessages.h"
#include "protocol/screenLight.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// What the two ends settle on over the connection that keeps order, after their greetings: the host says what will come (Agreement), and
// both say where their datagrams go (MediaWay).
namespace KytyLink {

enum class SoundCoding : uint16_t {
	Pcm16 = 1 // samples of 16 bits, little endian, the channels in turn, front left and right first
};

// What the pieces on the sound channel are, for the whole session: a title that changes its own is made to fit by the host.
struct SoundFormat {
	SoundCoding coding   = SoundCoding::Pcm16;
	uint32_t    rate     = 48000; // samples a second
	uint8_t     channels = 2;
	uint16_t    frames   = 0; // in each piece, one sample of each channel being a frame

	bool operator==(const SoundFormat&) const = default;
};

// The host chooses it from what both can do and says it before the first datagram, and again when the title's sizes or speed change: the
// newest counts. Session and sound stay as they are.
struct Agreement {
	uint32_t session = 0; // in the header of every datagram; never 0
	Codec    codec   = Codec::PyroWave1;
	Colour   colour  = Colour::Sdr709;
	uint32_t width   = 0; // of what is shown, at most: one picture for a screen, or both eyes side by side
	uint32_t height  = 0;
	bool     eyes    = false;
	uint32_t rate    = 60000; // pictures in 1000 s
	uint32_t picture_bytes  = 0; // of one coded picture at most, when the network gives it. The app's ceiling is in it, and in `rate`
	uint32_t picture_pieces = 0; // the largest one that the app has room for, as it said in its greeting. Later its reports say it.
	std::optional<SoundFormat> sound = {}; // none: there is no sound
	// Whether the title's own picture is HDR, whatever `colour` it goes out in. Not there: the host does not say it, and does not know SdrLook either.
	std::optional<bool> title_hdr = {};
	// What the title was told last of the screen that it is seen on: its picture keeps to that. Not there: it has not asked.
	std::optional<ScreenLight> title_light = {};

	bool operator==(const Agreement&) const = default;
};

// An IPv6 address; one of IPv4 as ::ffff:a.b.c.d.
using AddressBytes = std::array<uint8_t, 16>;

// Where the sender of this message takes datagrams. Each side sends one, and then both send first, so that their firewalls take what comes for
// an answer. The keys are not in it: the connection itself tells the app them before the host's (ControlWay::TakeKeys).
struct MediaWay {
	static constexpr size_t MAX_ADDRESSES = 8;

	uint32_t                                session   = 0;
	uint16_t                                port      = 0; // UDP
	uint8_t                                 count     = 0; // of addresses, the likeliest first; at least one
	std::array<AddressBytes, MAX_ADDRESSES> addresses = {};

	bool operator==(const MediaWay&) const = default;
};

// Each writes a whole message, or gives 0: something in it cannot be, or it does not fit. Reading refuses the same, and leaves an empty one. A
// codec, colour or sound coding that this build does not know is handed on for the caller to refuse.
size_t WriteAgreement(const Agreement& agreement, std::span<uint8_t> out);
bool   ReadAgreement(std::span<const uint8_t> message, Agreement& agreement);
size_t WriteMediaWay(const MediaWay& way, std::span<uint8_t> out);
bool   ReadMediaWay(std::span<const uint8_t> message, MediaWay& way);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_AGREEMENT_H_
