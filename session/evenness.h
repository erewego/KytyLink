#ifndef KYTYLINK_SESSION_EVENNESS_H_
#define KYTYLINK_SESSION_EVENNESS_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace KytyLink {

// How evenly a title's pictures come, and go to the screen: for somebody who says that it stutters, so that it is known where. What counts as even is the title's own
// pace, taken from when the host sent the pictures before and after: 30 a second is as good as 120, and one that goes from 60 to 30 or stands still does not stutter.
//
// A picture is noted in a few numbers; all sums are made once a second, some time later, when it is known what came after. It asks for no memory. One caller at a time.
class Evenness {
public:
	// Where the longest gap of a second came about.
	enum class Where : uint8_t { Host, Way, Here };

	struct Second {
		uint32_t at_s         = 0; // after the first picture
		uint32_t came         = 0; // whole
		uint32_t shown        = 0;
		uint32_t replaced     = 0; // whole, and not seen, because a newer one went to the screen
		uint32_t lost         = 0; // did not come, or not whole
		uint32_t too_long     = 0; // pictures that stayed on the screen much longer than the title's pace
		uint32_t pace_us      = 0; // of the title, where that was worst
		uint32_t sent_gap_us  = 0; // the longest between two of them: when the host sent them,
		uint32_t came_gap_us  = 0; // when they were whole,
		uint32_t shown_gap_us = 0; // and on the screen
		uint32_t taken_us     = 0; // the longest from whole to where it was taken to be drawn,
		uint32_t handed_us    = 0; // and to where it was handed to the screen
		Where    where        = Where::Host;
		uint64_t from_us      = 0; // when it began, NowUs()
	};
	struct Sum { // of a connection
		struct Bad {
			uint32_t at_s   = 0;
			uint32_t gap_us = 0;
		};
		uint32_t               seconds   = 0; // in which there was something to be judged
		uint32_t               uneven    = 0;
		std::array<uint32_t, 3> by_where = {}; // of these
		uint32_t               gaps      = 0;
		uint32_t               too_long  = 0;
		uint32_t               still     = 0; // times that the title stood still
		uint32_t               half_us   = 0; // so long a picture stayed: in the middle, and all but one of 100 and of 1000
		uint32_t               most_us   = 0;
		uint32_t               nearly_all_us = 0;
		uint32_t               longest_us    = 0;
		bool                   by_screen     = false; // for most the driver said when they were seen; else it is when they were handed over
		std::array<Bad, 3>     worst     = {};
	};

	// All times but `sent_us` are NowUs(). A new connection:
	void Begin() { *this = Evenness(); }
	// The first piece of it is here. `sent_us` is the host's clock.
	void Began(uint32_t number, uint32_t sent_us, uint64_t at_us);
	void Whole(uint32_t number, uint64_t at_us);
	void Taken(uint32_t number, uint64_t at_us);
	void Shown(uint32_t number, uint64_t at_us);
	// As PlayerFeed::Seen.
	void Seen(uint32_t number, uint64_t at_us, bool ever);
	void Refreshes(uint64_t every_us) { m_refresh_us = every_us; }
	// Whether the player can see the title at all. When not, no picture is missed.
	void Watched(bool is) { m_anew = m_anew || !is; }
	// Nothing more comes.
	void End() { m_over = true; }

	// The next second that was uneven, to be asked until there is none. After End also the last ones.
	bool              TakeUneven(uint64_t now_us, Second& second);
	[[nodiscard]] Sum All() const; // that was judged

	// In a line. Without the names of anything.
	static void Say(const Second& second, std::span<char> text);
	static void Say(const Sum& sum, std::span<char> text);

private:
	struct Picture {
		uint32_t number   = 0;
		uint32_t sent_us  = 0;
		uint64_t whole_at = 0; // 0: it is not, here and below
		uint64_t taken_at = 0;
		uint64_t shown_at = 0;
		uint64_t seen_at  = 0;
		bool     never    = false; // seen
		bool     anew     = false; // the title could not be seen before it
	};
	struct Step { // from one picture to the next in the row
		uint32_t us    = 0; // when they were sent, and for each if some between them never came
		uint32_t apart = 0; // numbers
	};
	static constexpr size_t   ROOM       = 512; // pictures: two seconds at 240
	static constexpr size_t   BESIDE     = 5;   // so many before and after say what the pace is
	static constexpr size_t   MOST_GAP   = 500; // of the counts, half a millisecond each

	Picture*               Find(uint32_t number);
	void                   Sort(size_t& count);
	[[nodiscard]] uint32_t PaceAt(size_t i, size_t count) const;
	[[nodiscard]] uint32_t Limit(uint32_t pace_us) const;
	bool                   Judge(Second& second);
	[[nodiscard]] uint32_t Within(uint32_t of_1000) const;

	std::array<Picture, ROOM>      m_pictures = {};
	uint32_t                       m_newest   = 0;
	uint64_t                       m_begin    = 0;
	uint64_t                       m_from     = 0; // the second that is judged next
	uint64_t                       m_last_at  = 0;
	uint64_t                       m_refresh_us = 0;
	bool                           m_anew     = true;
	bool                           m_over     = false;
	std::array<const Picture*, ROOM> m_row    = {}; // while it is judged: those that are there, in order
	std::array<Step, ROOM>         m_steps    = {}; // to each from the one before
	std::array<uint32_t, MOST_GAP> m_counts   = {}; // of gaps on the screen
	uint32_t                       m_by_screen = 0; // of them
	Sum                            m_sum;
};

// A long session must not fill the report with this: so many lines a minute, and so many in all of it.
class FewLines {
public:
	static constexpr uint32_t IN_A_MINUTE = 5;
	static constexpr uint32_t IN_ALL      = 120;

	bool May(uint64_t now_us, uint32_t gap_us);
	void Anew() { m_all = 0; } // another session, of which something is to be told too. (Not the minute's: a connection that comes and goes is none)

	struct LeftOut {
		uint32_t lines  = 0;
		uint32_t gap_us = 0; // the longest
	};
	LeftOut TakeLeftOut(); // since the last call

private:
	uint64_t m_minute_at = 0;
	uint32_t m_minute    = 0;
	uint32_t m_all       = 0;
	LeftOut  m_left_out;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_EVENNESS_H_
