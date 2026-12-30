#ifndef KYTYLINK_PROTOCOL_PICTURERECEIVER_H_
#define KYTYLINK_PROTOCOL_PICTURERECEIVER_H_

#include "protocol/clock.h"
#include "protocol/datagram.h"
#include "protocol/pictureMessages.h"
#include "protocol/room.h"

#include <array>
#include <cstdint>
#include <span>

namespace KytyLink {

// A picture handed out. Its bytes stay until the next one is handed out.
class ReceivedPicture {
public:
	uint32_t                 number  = 0; // the sender's count; begins anew with another sender
	std::span<const uint8_t> facts;
	uint32_t                 packets = 0;
	uint32_t                 coarse  = 0;
	uint32_t                 missing = 0; // so many of the packets are not there

	// Empty when it is missing.
	[[nodiscard]] std::span<const uint8_t> Packet(uint32_t i) const {
		return i < packets ? m_packets.subspan(i * PIECE_BYTES, m_sizes[i]) : std::span<const uint8_t> {};
	}

private:
	friend class PictureReceiver;

	std::span<const uint8_t>  m_packets;
	std::span<const uint16_t> m_sizes;
};

struct PictureReceiverSettings {
	uint32_t most_packets = 2048; // a picture with more is not taken
};

struct PictureReceiverCounts {
	uint64_t pieces   = 0; // that were new
	uint64_t doubled  = 0;
	uint64_t old      = 0; // of a picture that is over
	uint64_t refused  = 0; // broken, or at odds with the picture's other pieces
	uint64_t whole    = 0; // pictures that became whole
	uint64_t asked    = 0; // pieces asked for, each time
	uint64_t asks     = 0; // datagrams
	uint64_t replaced = 0; // whole pictures that a newer whole one replaced before anyone took them
	uint64_t no_room  = 0; // pictures not taken because there was no memory for them; the host hears how big they may be
};

// The app's end of the picture channel. Keeps the picture handed out last and up to three that are arriving; mostly it is one, and
// then there is no memory for more. It is asked for when a picture is bigger than any before, never for more than `most_packets`. When
// there is none left, the host is told how big a picture may be so that two fit, one that is shown and one that arrives, or three once one
// had to be mended meanwhile. Later it is tried again whether there is more. One caller at a time.
class PictureReceiver {
public:
	explicit PictureReceiver(const PictureReceiverSettings& settings);

	// Before the first picture: asks for the memory of all four at this size, so that a lack of it shows at the start. False: there is not
	// enough, nothing is held, and RoomNow says what there is.
	bool Reserve(uint32_t packets, uint32_t facts_bytes);
	// The largest picture that there is memory for as far as is known, in pieces, the facts' included. For the greeting; later the reports
	// say it by themselves.
	[[nodiscard]] uint32_t RoomNow() const { return m_room; }

	// What came from the host on the picture channel.
	void Receive(uint64_t now_us, const Opened& message);

	// Fills in the next datagram that is due (asking again, reports) and returns its size, 0 when none is. To be called until it
	// returns 0, best after all datagrams that are waiting were received: then one question covers a whole gap.
	size_t                 Next(uint64_t now_us, DatagramEnd& end, std::span<uint8_t> datagram);
	[[nodiscard]] uint64_t NextDue() const;

	// The facts of the whole picture with this number, while it waits to be taken: until the next call of anything here. Empty: it does not wait.
	[[nodiscard]] std::span<const uint8_t> FactsOf(uint32_t number) const;
	// The newest whole picture, once. Null: no newer one is whole.
	const ReceivedPicture* TakeWhole();
	// At the last moment for the caller's next refresh: a whole picture, else the fullest one that has its facts and all coarse
	// packets. `next_us` is when the caller will ask the next time. One whose first sending is still going on is not taken: it is
	// not broken, only not here yet. Nor is one that may still be mended by then, when the picture after it will hardly be whole by
	// then: waiting costs a refresh, but no picture. So a caller that refreshes faster than pictures come may ask at each refresh.
	const ReceivedPicture* TakeAtDeadline(uint64_t now_us, uint64_t next_us);

	[[nodiscard]] uint32_t                     RoundTripUs() const { return m_trip_us; } // 0: not known yet
	[[nodiscard]] uint32_t                     Newest() const { return m_newest; }
	[[nodiscard]] const PictureReceiverCounts& Counts() const { return m_counts; }
	[[nodiscard]] size_t                       MemoryBytes() const;

private:
	enum class Use : uint8_t { Free, Arriving, Whole, HandedOut };

	struct Slot {
		Use      use         = Use::Free;
		bool     reported    = false;
		uint32_t number      = 0;
		uint32_t facts_bytes = 0;
		uint32_t facts       = 0; // pieces
		uint32_t facts_piece = 0; // bytes of each but the last
		uint32_t packets     = 0;
		uint32_t coarse      = 0;
		uint32_t sent_so_far = 0;
		uint32_t noticed_to  = 0; // the pieces before this one are here or in `open`
		uint32_t mark        = 0; // the pieces before this one had been sent at mark_at
		uint64_t mark_at     = 0;
		uint32_t started_us  = 0; // the host's clock
		uint64_t last_at     = 0; // when anything was last received
		uint64_t last_came   = 0; // and when that had come
		uint64_t quiet_due   = NEVER; // when it has been quiet for too long
		uint64_t overtaken   = NEVER; // when a newer picture began to arrive
		uint64_t ask_due     = NEVER;

		uint32_t here      = 0;
		uint32_t here_must = 0; // of the facts and coarse packets
		uint32_t firsts    = 0;
		uint32_t asked     = 0;
		// Of first sendings, for the report: when they came, which is earlier than when they were received if our thread was late.
		uint64_t first_at      = 0;
		uint64_t last_first_at = 0;
		uint32_t arrived_bytes = 0; // of all sendings, up to last_first_at
		uint32_t bytes_since   = 0; // and after it
		uint32_t behind_us     = UINT32_MAX;
		uint32_t waited_us     = UINT32_MAX;
		uint32_t last_wait_us  = 0;

		Room<uint8_t>  bytes;
		Room<uint16_t> sizes; // 0: not here
		Room<uint8_t>  seen_first;
		Room<uint8_t>  rounds; // how often it was asked for
		Room<uint64_t> ask_at; // when to ask for it, again
		Room<uint16_t> open;   // noticed as missing, in order
		uint32_t       open_count = 0;

		bool                   AtLeast(size_t pieces);
		void                   Release();
		[[nodiscard]] uint32_t Pieces() const { return facts + packets; }
		[[nodiscard]] bool     Usable() const { return here_must == facts + coarse; }
	};

	// The smallest value of the last few seconds, of values that may wrap around.
	class Smallest {
	public:
		void                   Note(uint64_t now_us, uint32_t value);
		[[nodiscard]] uint32_t Value() const;

	private:
		uint32_t m_now    = 0;
		uint32_t m_before = 0;
		uint64_t m_since  = 0;
		bool     m_any    = false;
	};

	Slot*                  Find(uint32_t number);
	Slot*                  Open(uint64_t now_us, const PieceHead& head);
	bool                   HasRoom(Slot& slot, uint32_t pieces);
	void                   FindRoom(uint64_t now_us, uint32_t pieces);
	[[nodiscard]] uint32_t MostPieces() const { return MAX_FACTS_PIECES + m_most_packets; }
	void                   Close(Slot& slot);
	void                   BeginAnew();
	void                   EndUpTo(uint32_t number, const Slot* keep);
	void                   Store(Slot& slot, uint64_t now_us, uint64_t came_us, const PieceHead& head, bool first, std::span<const uint8_t> data);
	void                   Notice(Slot& slot, uint32_t up_to, uint64_t now_us);
	void                   NoteClocks(uint64_t came_us, const PieceHead& head);
	void                   Report(Slot& slot, bool whole);
	const ReceivedPicture* HandOut(Slot& slot);
	size_t                 AskAgain(Slot& slot, uint64_t now_us, DatagramEnd& end, std::span<uint8_t> datagram);
	size_t                 SendReports(uint64_t now_us, DatagramEnd& end, std::span<uint8_t> datagram);
	[[nodiscard]] uint32_t EchoStamp(uint64_t now_us) const;
	[[nodiscard]] uint64_t GapUs(const Slot& slot) const;
	[[nodiscard]] uint64_t LateUs(const Slot& slot) const;
	[[nodiscard]] uint64_t QuietUs(const Slot& slot) const;
	[[nodiscard]] uint64_t AnswerUs() const;

	uint32_t            m_most_packets;
	LatestTime          m_time;
	std::array<Slot, 4> m_slots;
	ReceivedPicture     m_out;
	SenderWatch         m_sender;
	uint32_t            m_newest      = 0; // number of the newest picture that began to arrive
	uint32_t            m_ended       = 0; // pictures up to this one are over
	uint32_t            m_no_room     = 0; // the last one there was no memory for
	uint32_t            m_newest_at   = 0; // when it was started, the host's clock
	uint32_t            m_interval_us = 0; // from the picture before to it; 0: not known

	int32_t  m_mended   = 0; // the share of pictures lately that lost something: 256 is all
	uint64_t m_pause_us = 0; // the longest one lately between pieces that ended by itself
	uint32_t m_disorder = 4; // so many pieces later one may still come by itself
	uint64_t m_came_us  = 0; // when the last one came
	Smallest m_offset;       // our clock less the host's, plus the way here
	Smallest m_least_trip;
	uint32_t m_trip_us     = 0;
	uint32_t m_trip_dev_us = 0;
	uint32_t m_host_stamp  = 0;
	uint64_t m_host_at     = 0;
	bool     m_host_any    = false;

	uint32_t m_room;                        // pieces; MostPieces(): no lack is known
	uint32_t m_room_for    = 2;             // so many pictures at once
	uint32_t m_room_wanted = 0;             // the largest picture that there was no memory for
	uint64_t m_room_again  = 0;             // when to look again; 0: so long after the next call
	uint64_t m_room_wait   = ROOM_AGAIN_US; // and how long after that
	bool     m_room_short  = false;         // there was a lack some time
	uint64_t m_repeat_at   = NEVER;         // when to say again how much there is
	uint64_t m_repeat_us   = 0;

	Reports m_reports;
	bool    m_reports_due = false;

	PictureReceiverCounts m_counts;
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_PICTURERECEIVER_H_
