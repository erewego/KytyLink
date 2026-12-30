#ifndef KYTYLINK_PROTOCOL_PICTUREMESSAGES_H_
#define KYTYLINK_PROTOCOL_PICTUREMESSAGES_H_

#include "protocol/datagram.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// The picture channel. A picture is a row of pieces: first its facts, cut into pieces of one size, then its coded packets, one
// piece each, the coarse ones first. The host sends pieces, the app asks for missing ones and reports how each picture fared.
//
// The two clocks have nothing to do with each other. Both sides stamp what they send, and give the other's last stamp back
// advanced by how long they had it: what is left to the present is the time there and back.
namespace KytyLink {

inline constexpr size_t   PIECE_BYTES       = 1392;
inline constexpr size_t   LEAST_FACTS_PIECE = 1024; // of facts that are cut for a narrow way
inline constexpr uint32_t MAX_FACTS_BYTES   = 128u * 1024u;
inline constexpr uint32_t MAX_FACTS_PIECES  = MAX_FACTS_BYTES / static_cast<uint32_t>(LEAST_FACTS_PIECE);
inline constexpr uint32_t MAX_PACKETS       = 16384; // of one picture, whatever was agreed
static_assert(MAX_FACTS_PIECES + MAX_PACKETS <= UINT16_MAX);

constexpr uint32_t FactsPieces(uint32_t facts_bytes, uint32_t piece_bytes = PIECE_BYTES) {
	return (facts_bytes + piece_bytes - 1) / piece_bytes;
}

// First: in the order of the pieces, each once. Second: facts and coarse packets once more. Again: asked for.
enum class PictureKind : uint8_t { First = 1, Second = 2, Again = 3, Ask = 16, Report = 17 };

struct PieceHead {
	uint32_t picture     = 0; // counts the pictures of one sender, from 1
	uint16_t piece       = 0;
	uint16_t packets     = 0;
	uint16_t coarse      = 0;
	uint16_t sent_so_far = 0; // how many pieces have gone out for the first time, this one included: shows gaps on every piece
	uint32_t facts_bytes = 0; // the lowest 20 bits of 32
	uint16_t facts_piece = PIECE_BYTES; // and the other 12: the size of each piece of them but the last
	uint32_t started_us  = 0; // the host's clock: when the picture's first piece was due
	uint32_t sent_us     = 0; // and this datagram
	uint32_t echo_us     = 0; // the app's stamp given back; 0: none yet
};
inline constexpr size_t PIECE_HEAD_BYTES = 28;
static_assert(PIECE_HEAD_BYTES + PIECE_BYTES == MAX_BODY);

struct PieceRange {
	uint16_t first = 0;
	uint16_t count = 0;
};

struct Ask {
	static constexpr size_t MAX_RANGES = 255;

	uint32_t                           stamp_us = 0; // the app's clock
	uint32_t                           echo_us  = 0; // the host's stamp given back: pieces sent after that moment cannot have been missed yet
	uint32_t                           picture  = 0;
	uint8_t                            count    = 0;
	std::array<PieceRange, MAX_RANGES> ranges   = {}; // in order, none touching what the one before covers
};

// How one picture fared. Arrivals are those at the app's system, where it says when they were (Opened::came_us), so that an app that is late does not look like a slow network.
struct PictureReport {
	uint32_t picture       = 0;
	bool     whole         = false;
	bool     usable        = false; // the facts and all coarse packets are there, so that it can be shown
	uint16_t pieces        = 0;
	uint16_t here          = 0; // pieces that arrived at all
	uint16_t lost          = 0; // whose first sending did not arrive
	uint16_t asked         = 0; // asked for again
	uint32_t on_way_us     = 0; // from the first piece leaving to the last needed one arriving; 0 when not whole
	uint32_t waited_us     = 0; // how much longer than the quickest one its last pieces were on the way: a queue
	uint32_t behind_us     = 0; // the same near its beginning: what waited already when it came
	uint32_t arrived_us    = 0; // time between the first and the last arrival of a first sending
	uint32_t arrived_bytes = 0; // and all that came in that time, answers included
	// Not in the message, the host's end fills them in: the round trip of this report, 0: not known, and what is left of it without the
	// shortest one there was. Unlike waited_us, which forgets, that also shows a queue that has stood for long.
	uint32_t trip_us  = 0;
	uint32_t queue_us = 0;
	// And how long the host itself took to send each piece once, which is longer than planned when its threads came late. 0: not known.
	uint32_t took_us = 0;
	bool     cut     = false; // it did not get to all of them, because it was late or the next picture came
};

struct Reports {
	static constexpr size_t MAX_COUNT = 4; // each report goes out this often, with the ones after it

	uint32_t                             stamp_us = 0;
	uint32_t                             echo_us  = 0;
	uint16_t                             room     = 0; // the app has memory for pictures of so many pieces, the facts' included
	uint8_t                              count    = 0; // 0: it is about the room alone, a picture had none
	std::array<PictureReport, MAX_COUNT> list     = {}; // oldest first
};

// Written to the start of `body`; the size, or 0 when it does not fit. Reading checks everything that can be checked without
// knowing the picture.
size_t WritePieceHead(const PieceHead& head, std::span<uint8_t> body);
bool   ReadPieceHead(std::span<const uint8_t> body, PieceHead& head, std::span<const uint8_t>& data);
size_t WriteAsk(const Ask& ask, std::span<uint8_t> body);
bool   ReadAsk(std::span<const uint8_t> body, Ask& ask);
size_t WriteReports(const Reports& reports, std::span<uint8_t> body);
bool   ReadReports(std::span<const uint8_t> body, Reports& reports);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_PICTUREMESSAGES_H_
