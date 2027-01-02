#ifndef KYTYLINK_PROTOCOL_CONTROL_H_
#define KYTYLINK_PROTOCOL_CONTROL_H_

#include "protocol/bytes.h"
#include "protocol/entries.h"
#include "protocol/wishes.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// Every message on the connection that keeps order begins with the same 8 bytes: "KYLK", its kind, and how many bytes follow. So
// one of a kind that this build does not know is skipped by its size. Then come entries of (id, value), as entries.h has them.
namespace KytyLink {

inline constexpr uint32_t CONTROL_MAGIC      = 0x4b4c594bu;
inline constexpr size_t   CONTROL_HEAD_BYTES = 8;
inline constexpr size_t   MAX_CONTROL        = 4096; // the head included

enum class ControlKind : uint16_t {
	Greeting  = 1, // each side, first (greeting.h)
	Agreement = 2, // host: what will come (agreement.h)
	Pad       = 3, // app: a pad is there, or something about it changed (pads.h)
	PadGone   = 4, // app
	Recentre  = 5, // app: where the player's head is now is straight ahead of the seat. Host: the player wants that, in the title; the app moves the seat and then says it itself
	Close     = 6, // either: the last message
	Ping      = 7, // either: is the other one still there; it answers with a Pong of the same number
	Pong      = 8,
	MediaWay  = 9, // each side: where its datagrams are to go (agreement.h)
	Microphone = 10, // host: it listens to a pad's microphone, or no longer (padSound.h)
	Overlay      = 11, // host: its menu or a message over the title's picture changed (overlay.h)
	OverlayPiece = 12, // host: the pixels of that
	Figures      = 13, // app: how the title was seen there in the last second (figures.h)
	Network      = 14, // host: what it kept back of the title's pictures in the last second, because the network does not carry more (figures.h)
	Place        = 15, // host: which player the app is now
	Covered      = 16, // app: something of its system lies over the title, or no longer
	TvPicture    = 17, // host: what the TV shows while the player sees a title with two eyes
	Card         = 32, // each, only while they are paired: its lasting key and name (pairing.h). Up to 47 is kept for that
	Enter        = 48, // app, first in place of its greeting: this connection is one to the library, and so are all below (library.h). Up to 79 is kept for that
	Library      = 49, // host: a list of titles begins
	Title        = 50, // host: one of them
	Now          = 51, // host: what goes on
	Start        = 52, // app
	CloseTitle   = 53, // app
	Answer       = 54, // host, to these two
	ArtAsk       = 55, // app
	Art          = 56, // host: a title's picture comes, or does not
	ArtPiece     = 57  // host
	                   // From 256 on: between two programs of one machine (local.h)
};

struct ControlHead {
	uint16_t kind = 0;
	size_t   size = 0; // of the whole message
};

// False: fewer than CONTROL_HEAD_BYTES, too big, or not this protocol: then nothing after it can be read either.
bool ReadControlHead(std::span<const uint8_t> first_bytes, ControlHead& head);

// A message of this kind, whole and nothing after it. What is in it.
bool ReadControl(std::span<const uint8_t> message, ControlKind kind, std::span<const uint8_t>& entries);

// The message's size, or 0: it did not fit.
template <typename Fill>
size_t WriteControl(ControlKind kind, std::span<uint8_t> out, Fill fill) {
	ByteWriter w(out.first(std::min(out.size(), MAX_CONTROL)));
	w.U32(CONTROL_MAGIC);
	w.U16(static_cast<uint16_t>(kind));
	w.U16(0);
	fill(w);
	w.SetU16(CONTROL_HEAD_BYTES - 2, w.Written() - std::min(w.Written(), CONTROL_HEAD_BYTES));
	return w.Ok() ? w.Written() : 0;
}

enum class CloseReason : uint16_t {
	Other      = 0, // also one that this build does not know
	Left       = 1, // the player did it
	TitleEnded = 2,
	NoRoom     = 3, // no memory for what was asked for
	NoneShared = 4, // no codec or colour that both have
	Broken     = 5, // the other side sent what cannot be
	Busy       = 6, // another app is there
	Unpaired   = 7  // who says it has taken the other one off its list: they are not paired any more
};

struct Close {
	CloseReason           reason = CloseReason::Other;
	std::array<char, 128> text   = {}; // more about it, for the player; UTF-8 up to a zero

	bool operator==(const Close&) const = default;
};

// Each writes a whole message, or gives 0: something in it cannot be, or it does not fit. Reading refuses the same, and leaves an empty one.
size_t WriteClose(const Close& close, std::span<uint8_t> out);
bool   ReadClose(std::span<const uint8_t> message, Close& close);
// `clock_us`: of a Pong, the clock of the one who answers, when it does. One without it is as good for all but BestWay.
size_t WritePing(ControlKind ping_or_pong, uint64_t number, std::span<uint8_t> out, std::optional<uint64_t> clock_us = {});
bool   ReadPing(std::span<const uint8_t> message, ControlKind ping_or_pong, uint64_t& number, std::optional<uint64_t>* clock_us = nullptr);
size_t WriteRecentre(std::span<uint8_t> out);
bool   ReadRecentre(std::span<const uint8_t> message);
// `player`: 1 and up, or 0: none of the app's pads has a player. The host says it when the app has come and each time that it has become another, whatever has made it so. An app that does not
// know the message skips it, and of a host that never says it the app only knows what its own player has chosen.
size_t WritePlace(uint8_t player, std::span<uint8_t> out);
bool   ReadPlace(std::span<const uint8_t> message, uint8_t& player);
// The app says it at each change, and soon after it has come when it is so already: until then nothing lies there. A host that does not know the message skips it.
size_t WriteCovered(bool covered, std::span<uint8_t> out);
bool   ReadCovered(std::span<const uint8_t> message, bool& covered);

// The setting is the emulator's. It is said to an app with Capability::TvPicture soon after it has come, each time that it has become another, and as the answer each time that the app's player has chosen.
size_t WriteTvPicture(TvShows shows, std::span<uint8_t> out);
bool   ReadTvPicture(std::span<const uint8_t> message, TvShows& shows); // false as well: a number that is none

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_CONTROL_H_
