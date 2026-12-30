#ifndef KYTYLINK_PROTOCOL_RATE_H_
#define KYTYLINK_PROTOCOL_RATE_H_

#include "protocol/clock.h"
#include "protocol/pictureMessages.h"
#include "protocol/pictureSender.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace KytyLink {

struct RateSettings {
	uint32_t least_bytes = 60000;   // of a coded picture, below which it is not worth sending
	uint32_t most_bytes  = 1220000; // what was asked for
	uint32_t period_us   = 16667;   // as told; pictures that come faster are noticed
	uint32_t waiting_us  = 800;     // so much longer than its first pieces a picture's last ones may be on the way
};

// Decides how many bytes the next pictures may have and over which part of their time they go out, from the reports about the ones
// before.
//
// The bytes. When a picture arrives more slowly than it was sent, so that its last pieces wait longer than its first ones, or when much is
// lost all the time, the time its pieces took says what the network carries, and the next pictures get what fits in their time at that rate.
// What was sent since is still in the network then: the next picture is smaller by it, or left out when even the least is too much or two
// pictures' time would not do. If one that was sent before that and is bigger arrives without waiting, the network carries that much, and only
// its way had become longer.
// Not the time that the host itself took longer to send it, because its threads came late (PictureReport::took_us). The app leaves its own out before it reports.
// A few lost pieces alone are no reason: they are sent again. When nothing is heard at all, half, and half again.
// Up slowly, a step with each picture that was whole and hardly waited: from nothing to all in 8 s, near the last limit found in
// a quarter of that speed. Many pictures with holes: a little less, taken back when it does not help.
//
// The way. The time there and back without any queue is the shortest one seen. When it stays longer for all pieces alike, that is a queue that
// is always full, or another way through the network. Pictures are left out until any queue is empty; what is still longer then is the way.
//
// The part of the time: what is left after it is there to ask for what was lost and to send it again. It begins at 65 %. While many
// pictures have lost something, as much is left as a question and its answer take and some time to notice, or two of them when some
// pictures do not become whole all the same; 55 % is the least. When the network does not give what was asked, a loss in the last seconds is
// enough for that, and more time is left to notice: a radio loses in spells, and the next one finds the pictures as big as they can be.
// When none was lost there, it goes up to 72 %: that much bigger can the pictures be.
//
// Memory that is short, here or in the app, is a limit beside that: it says nothing about the network, and as soon as there is more, the
// pictures are as big as before.
class RateControl {
public:
	enum class Reason : uint8_t { AsAsked, Rising, Holding, Queue, Lost, Holes, Silence, AppRoom, HostRoom };

	explicit RateControl(const RateSettings& settings);

	// The most bytes the next coded picture should have, without its facts.
	[[nodiscard]] uint32_t Bytes() const;

	// Before each picture is coded, what PictureSender::RoomNow says: no bigger ones from now on, also when that is under the least size.
	void RoomIs(const PictureRoom& room) { m_room = room; }
	// Before each picture is coded: this one had better not be sent, the network is still busy with those before.
	bool LeaveOut(uint64_t now_us);

	// Whether the network would carry pictures of so many bytes: those that go out are as fast on their way as such a one would be, in a smaller part of their time. More than what is asked
	// for: only while they have all of that. Not more: only while they have clearly less, for then nothing else shows whether the network is still that slow. 0: no more of that.
	void Try(uint32_t bytes) { m_try_bytes = bytes; }
	struct Tried {
		uint32_t pictures = 0;
		uint32_t waited   = 0; // of these, that waited in the network, or never became whole
	};
	Tried TakeTried() { return std::exchange(m_tried, {}); }

	// How the next picture goes out, for PictureSender::Begin.
	[[nodiscard]] Pace NextPace() const { return {.period_us = m_period_us, .first_percent = TriesNow() ? std::max(static_cast<uint32_t>(uint64_t {m_first_percent} * m_bytes / m_try_bytes), 1u) : m_first_percent}; }

	// Directly after each picture was begun; one that replaced a waiting one has the same number. Notices when the reports stop.
	void Sent(uint64_t now_us, uint32_t picture, uint32_t coded_bytes, uint32_t facts_bytes);
	void Reported(uint64_t now_us, const PictureReport& report);
	// Another size was asked for, or the title says that its speed changed. `carried`: it was tried, and the network carries what is asked for now.
	void Change(const RateSettings& settings, bool carried = false);

	[[nodiscard]] Reason   Why() const;
	[[nodiscard]] uint32_t GetsThroughKbit() const { return m_through_kbit; } // as measured when it last was the limit; 0: never
	// One line for a status: what was asked, what runs, why. What was written, always ended by a zero.
	size_t Describe(std::span<char> text) const;

private:
	struct SentPicture {
		uint32_t number      = 0;
		uint32_t coded_bytes = 0;
		uint32_t bytes       = 0; // all that goes out of it
		uint32_t first_us    = 0; // over this time
		uint64_t at          = 0;
		bool     tried       = false; // Try
	};

	[[nodiscard]] bool     TriesNow() const;
	[[nodiscard]] uint32_t FirstUs() const { return static_cast<uint32_t>(uint64_t {m_period_us} * m_first_percent / 100); }
	[[nodiscard]] uint64_t NextAt() const { return m_pictures[m_sent % m_pictures.size()].at + m_period_us; }
	void                   Scale(uint64_t to, uint64_t from);
	void                   ChooseShare(const PictureReport& report, bool holes);
	bool                   Lower(uint64_t now_us, uint64_t bytes, Reason reason);
	bool                   Reckon(uint64_t now_us, const PictureReport& report);
	bool                   Stands(uint64_t now_us, const PictureReport& report, uint32_t grew_us);
	void                   CountHoles(uint64_t now_us, uint32_t pictures, uint32_t holes);

	RateSettings m_asked;
	PictureRoom  m_room;
	LatestTime   m_time;
	Interval     m_interval;
	uint32_t     m_period_us;     // as told, or as it really is when that is shorter
	uint32_t     m_scaled_for_us; // the period that m_bytes was found with
	uint32_t     m_first_percent;
	uint32_t     m_try_bytes = 0;
	Tried        m_tried;
	uint32_t     m_bytes;         // what the network carries as far as is known, whatever there is room for
	Reason       m_reason       = Reason::AsAsked;
	uint32_t     m_facts_bytes  = 0;
	uint32_t     m_through_kbit = 0; // not 0 while m_busy_until counts
	uint64_t     m_busy_until   = 0; // the network, with what was sent

	// For the part of the time.
	uint32_t m_to_mend     = 0; // the share of pictures that lost something, lately: 65536 is all
	uint32_t m_not_mended  = 0; // and of those that did not become whole
	uint32_t m_trip_us     = 0; // mean
	uint32_t m_since_share = 0; // pictures since it was looked at

	uint32_t m_sent         = 0; // number of the last picture begun
	uint32_t m_reported     = 0;
	uint32_t m_limit        = 0; // to what they went; 0: never
	uint32_t m_before_quiet = 0; // what ran before the reports stopped
	uint64_t m_rise_from    = 0;
	uint64_t m_heard_at     = 0; // the last report, or the first picture after everything was reported
	uint32_t m_waited       = 0; // pictures in a row that waited too long
	uint32_t m_lost_share   = 0; // of pieces: 65536 is all, over the last pictures
	uint32_t m_longer_us    = 0; // so much longer than the shortest is the way now
	uint32_t m_standing     = 0; // reports in a row whose round trip was longer than that
	uint32_t m_patience;         // so many of them are a reason to empty the queue
	uint32_t m_met_us       = 0; // the queue that the last one met
	uint32_t m_emptied      = 0; // the last picture sent before that; 0: its outcome is known
	bool     m_leaving      = false; // pictures out until the network is not busy
	bool     m_left_out     = false; // that happened lately

	// Pictures with holes are counted in rounds of HOLES_ROUND, to compare one with the next.
	uint32_t m_round_count  = 0;
	uint32_t m_round_holes  = 0;
	uint32_t m_holes_before = 0; // in the round that made the pictures smaller; 0: none did
	uint32_t m_bytes_before = 0; // and how big they were
	uint32_t m_rounds_quiet = 0; // so many rounds nothing is done about holes, since it did not help

	std::array<SentPicture, 32> m_pictures = {}; // by number, the last ones
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_RATE_H_
