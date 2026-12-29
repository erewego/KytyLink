#ifndef KYTYLINK_PROTOCOL_PICTURESENDER_H_
#define KYTYLINK_PROTOCOL_PICTURESENDER_H_

#include "protocol/clock.h"
#include "protocol/datagram.h"
#include "protocol/pictureMessages.h"
#include "protocol/room.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace KytyLink {

struct PacketPlace {
	uint32_t offset = 0;
	uint32_t size   = 0; // 1 to PIECE_BYTES
};

struct CodedPicture {
	std::span<const uint8_t>     facts;   // up to MAX_FACTS_BYTES; opaque here
	std::span<const uint8_t>     bytes;   // the coder's output
	std::span<const PacketPlace> packets; // each decodable alone, places in `bytes`
	uint32_t                     coarse = 0; // so many of the first packets are the coarse parts
	uint32_t                     facts_piece = PIECE_BYTES; // LEAST_FACTS_PIECE to PIECE_BYTES: the facts are cut here, and not all ways carry the largest
};

struct PictureSenderSettings {
	uint32_t most_packets = 2048;       // of one picture; what the app agreed to
	uint32_t app_room     = UINT32_MAX; // Agreement::picture_pieces, until the app's reports say something newer
};

// How big a coded picture may be before memory is too little for it, for RateControl::RoomIs.
struct PictureRoom {
	enum class Of : uint8_t { Nobody, App, Host }; // who has too little

	Of       of    = Of::Nobody;
	uint32_t bytes = UINT32_MAX; // without its facts; 0: not even they fit, and the session can as well end
};

// How a picture goes out: RateControl::NextPace.
struct Pace {
	uint32_t period_us      = 16667; // until the next picture
	uint32_t first_percent  = 65;    // of that time over which it goes out; the rest is there to send again what was lost
	uint32_t second_percent = 18;    // and after that, facts and coarse packets once more
};

enum class Begun : uint8_t {
	Yes,
	BreaksLimit, // more than was agreed, or places outside its bytes
	NoRoom,      // no memory for one of this size: a smaller one may do, and RoomNow says how small
	AppNoRoom    // the same in the app
};

struct PictureSenderCounts {
	uint64_t pictures     = 0;
	uint64_t first_bytes  = 0; // whole datagrams, by why they were sent
	uint64_t second_bytes = 0;
	uint64_t again_bytes  = 0;
	uint64_t first        = 0; // and how many
	uint64_t second       = 0;
	uint64_t again        = 0;
	uint64_t left_out     = 0; // pictures that a newer one replaced before all of them had gone out
	uint64_t no_room      = 0; // that were not begun, here or for want of the app's
};

// The host's end of the picture channel. A newer picture ends the older one, but lets it go out once to its end: titles do not
// draw evenly, and a picture that is cut off is no use to anyone. So one is sent and at most one waits. When none of the last ones
// could be shown, a picture gets the time of two, of four, of eight, so that one arrives now and then instead of none ever. One caller
// at a time. Memory is asked for when a picture is bigger than any before.
//
// Another object may take over in the same session, to change the settings: the app's end begins anew with it.
class PictureSender {
public:
	explicit PictureSender(const PictureSenderSettings& settings);

	// Before the first picture: asks for the memory that pictures up to this size need, so that a lack of it shows at the start. False:
	// there is not enough, and nothing is held.
	bool Reserve(uint32_t packets, uint32_t facts_bytes);
	// Before each picture is coded, for the rate. The last pictures show how well the coder fills its packets, so now and then a picture may be
	// refused that kept to it. When there was no memory it is tried again later, with a picture that fits all the same.
	[[nodiscard]] PictureRoom RoomNow() const;
	// Copies the picture and starts sending it, or lets it wait until the one before is out; one that waits already is replaced, and
	// this one gets its number. With NoRoom one that waited is gone too, with BreaksLimit and AppNoRoom nothing has changed.
	Begun Begin(const CodedPicture& picture, uint64_t now_us, const Pace& pace);
	void End();

	// Fills in the next datagram that is due and returns its size, 0 when none is. To be called until it returns 0. That is 16 KB at most
	// when the caller comes when NextDue said, whatever the datagrams are. What one that came late has missed goes out little by little; one that
	// always does gets as much more each time as it takes.
	size_t Next(uint64_t now_us, DatagramEnd& end, std::span<uint8_t> datagram);
	// What Next has given is out of the caller's hands only now, much later than it was told then: he came late himself, and what waited for him did not wait in the network.
	void Left(uint64_t now_us);
	// When to call Next again. Datagrams are due in groups, so that a thread that sleeps until then does not wake for each one. One that
	// comes later sends later, and leaves less time to repair the picture.
	[[nodiscard]] uint64_t NextDue() const;

	// What came from the app on the picture channel.
	void Receive(uint64_t now_us, const Opened& message);
	// Each picture's report once, in order.
	bool TakeReport(PictureReport& report);

	[[nodiscard]] uint32_t                   Number() const { return m_number; } // of the last picture begun
	[[nodiscard]] bool                       IsStarved() const { return m_patience > 1; } // none of the last ones could be shown, so that a picture gets the time of several
	[[nodiscard]] uint32_t                   RoundTripUs() const { return m_round_trip_us; } // 0: not known yet
	[[nodiscard]] const PictureSenderCounts& Counts() const { return m_counts; }
	[[nodiscard]] size_t                     MemoryBytes() const;

private:
	struct Piece {
		uint32_t offset     = 0;
		uint32_t sent_us    = 0; // low half of the clock
		uint16_t size       = 0;
		uint8_t  times      = 0;
		bool     in_answers = false;
	};

	struct Took { // the first sending of a picture
		uint32_t number  = 0;
		uint64_t from_us = 0;
		uint64_t to_us   = 0; // so far
		bool     all     = false;
	};

	struct Repeat {
		uint64_t due   = 0;
		uint16_t piece = 0;
	};

	struct Picture {
		Room<uint8_t>  bytes; // the facts, then the packets one behind the other
		Room<Piece>    piece;
		Room<uint16_t> answers; // a ring of pieces to send again; each is in it once at most
		Room<Repeat>   repeats; // of answers, a little later; used from the start
		uint32_t       number      = 0;
		uint32_t       pieces      = 0; // 0: nothing to send
		uint32_t       packets     = 0;
		uint32_t       coarse      = 0;
		uint32_t       facts_bytes = 0;
		uint32_t       facts_piece = 0;
		uint32_t       period_us   = 0;
		uint32_t       first_us    = 0;
		uint32_t       second_us   = 0;
		uint32_t       first_step  = 1; // from one group to the next
		uint32_t       second_step = 1;
		uint32_t       second_end  = 0; // pieces that go out a second time

		bool                   AtLeast(size_t some_bytes, size_t some_pieces);
		void                   Release();
		[[nodiscard]] uint32_t Holds() const; // so many pieces of any size
	};

	[[nodiscard]] const Picture& Going() const { return m_pictures[m_going]; }
	[[nodiscard]] uint32_t       MostPieces() const { return MAX_FACTS_PIECES + m_settings.most_packets; }
	bool                         HasRoom(Picture& next, size_t bytes, uint32_t pieces);
	void                         FindRoom(Picture& next, uint64_t now_us, uint32_t pieces);
	void                         LookForRoom(Picture& next, uint64_t now_us);
	void                         Start(uint64_t now_us);
	[[nodiscard]] uint64_t       FirstEnd() const { return m_started_us + m_shift_us + Going().first_us; }
	[[nodiscard]] uint64_t       NextFrom() const; // when one that waits may take over
	[[nodiscard]] uint64_t       FirstDue() const;
	[[nodiscard]] uint32_t       FirstsBehind(uint64_t now_us) const;
	[[nodiscard]] uint64_t       SecondDue() const;
	[[nodiscard]] uint64_t       AnswerGap() const;
	[[nodiscard]] uint64_t       SlotUs() const { return std::max(Going().first_step / 2, 1u); }
	[[nodiscard]] uint64_t       AnswerDue() const;
	size_t                       Send(uint32_t piece, PictureKind kind, uint64_t now_us, DatagramEnd& end, std::span<uint8_t> datagram);
	void                         Answer(const Ask& ask, uint64_t now_us);
	uint32_t                     NoteStamps(uint32_t stamp_us, uint32_t echo_us, uint64_t now_us); // the round trip, 0: not known

	PictureSenderSettings  m_settings;
	LatestTime             m_time;
	std::array<Picture, 2> m_pictures;
	uint32_t               m_going   = 0;     // the one that is sent
	bool                   m_waiting = false; // the other one is next
	uint32_t               m_repeats_at    = 0;
	uint32_t               m_repeats_count = 0;
	uint32_t               m_answers_at    = 0;
	uint32_t               m_answers_count = 0;
	uint64_t               m_answers_until = 0; // the answers so far would have taken until then at the picture's pace

	uint32_t m_app_room; // pieces
	uint32_t m_own_room;
	uint32_t m_room_wanted  = 0; // the largest picture that there was no memory for here
	uint64_t m_room_again   = 0; // when to try it again
	uint64_t m_room_wait    = ROOM_AGAIN_US;
	uint32_t m_facts_pieces  = 0;    // of the last picture
	uint32_t m_packet_bytes  = 1024; // the least mean of a picture's packets lately
	uint32_t m_packet_before = 1024; // and before that
	uint32_t m_packets_seen  = 0;    // pictures

	uint64_t m_slot_at   = 0; // so many datagrams may still go out in the time from here on
	uint32_t m_slot_left;
	uint32_t m_usual_us  = 0; // between two calls while a picture goes out

	uint32_t m_number      = 0;
	uint64_t m_started_us  = 0;
	uint64_t m_shift_us    = 0; // how far the plan was moved because the caller came late
	uint32_t m_first_next  = 0;
	uint32_t m_second_next = 0;
	uint32_t m_patience    = 1; // a picture gets the time of so many
	uint32_t m_unusable    = 0; // so many in a row could not be shown since that was changed
	uint32_t m_usable      = 0; // or could

	std::array<Took, 16> m_took      = {}; // by number, the last ones
	bool                 m_leaves    = false; // a piece of the first sending was given since the last call of Left

	uint32_t m_app_stamp_us  = 0;
	uint64_t m_app_stamp_at  = 0;
	bool     m_app_stamp     = false;
	uint32_t m_round_trip_us = 0;
	uint32_t m_least_trip_us = UINT32_MAX;

	std::array<PictureReport, 16> m_reports       = {};
	uint32_t                      m_reports_at    = 0;
	uint32_t                      m_reports_count = 0;
	uint32_t                      m_reported      = 0; // number of the newest one

	PictureSenderCounts m_counts;
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_PICTURESENDER_H_
