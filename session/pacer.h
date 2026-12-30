#ifndef KYTYLINK_SESSION_PACER_H_
#define KYTYLINK_SESSION_PACER_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace KytyLink {

// How pictures that say when they are due (PictureFacts::due_us) go to the screen.
enum class Pacing : uint8_t {
	Off,       // when they come
	Automatic, // the early ones wait, for as long as costs the title next to no delay
	Even,      // more of them wait, and longer
	Compare    // Off and Even (Automatic where that is not to be had) in turn, ten seconds each, for a report that has both
};

// When to show each picture of a title. The host says when it gave a picture to its own screen; from there to here one takes longer than another, because the host was not ready with it or because the network is
// uneven. So one that is here early waits until as long after its due time as a share of the last ones had taken. One that is here later than that is shown at once and changes nothing for the others.
//
// The two clocks need not be compared: how far they are apart is in all of these times alike. Times in, a moment out: it has no clock and asks for no memory. One caller at a time.
class Pacer {
public:
	static constexpr size_t   ROOM    = 128;   // pictures that count
	static constexpr size_t   LEAST   = 16;    // before there are so many none waits
	static constexpr uint64_t MOST_US = 12000; // that one waits, and never longer than half of what is between two of the title's
	// So many of 100 pictures are here by the moment that the others wait for. (Calculated from recordings of 33 sessions: with 40 the delay in the middle grows by 0.1 ms, with 75 by 3.)
	static constexpr size_t AUTOMATIC = 40;
	static constexpr size_t EVEN      = 75;
	// Where nearly all come at their time by themselves, waiting would only make all of them later (by 0.8 ms with 75): none waits while so many of 100 are no more than NEAR_US from the one in the middle, and
	// they do again when there are fewer than the other number.
	static constexpr int64_t NEAR_US      = 2000;
	static constexpr size_t  EVEN_NOW     = 80;
	static constexpr size_t  UNEVEN_AGAIN = 70;

	// A new connection:
	void Begin() { *this = Pacer(); }
	// The first piece of a picture is here. `started_us` is the host's clock, PieceHead::started_us.
	void Began(uint32_t number, uint32_t started_us);
	// It is whole: when it is to be shown, at once (`whole_at`) or later. With Off and with Compare it is the caller who does not wait. `due_us` as in its facts.
	uint64_t Whole(uint32_t due_us, uint64_t whole_at, Pacing pacing);

	// From one picture of the title to the next, on average lately; 0: not known.
	[[nodiscard]] uint32_t PaceUs() const { return m_steps_count >= LEAST ? static_cast<uint32_t>(m_steps_sum / m_steps_count) : 0; }
	// Whether a screen that refreshes so often (0: not known) has room for Even: where it has hardly more refreshes than the title has pictures, one that waits falls into the refresh of the next one and is never
	// shown. Near the limit it stays as it was.
	bool EvenFits(uint64_t refresh_us);

private:
	void Forget();

	std::array<int32_t, ROOM>  m_late        = {}; // from when it was due until it was whole, less m_base
	size_t                     m_late_count  = 0;
	uint32_t                   m_base        = 0;
	std::array<uint32_t, ROOM> m_steps       = {};
	size_t                     m_steps_at    = 0;
	size_t                     m_steps_count = 0;
	uint64_t                   m_steps_sum   = 0;
	uint32_t                   m_number      = 0; // of the last one that began
	uint32_t                   m_started_us  = 0;
	bool                       m_even_fits   = true;
	bool                       m_uneven      = true; // they do not come evenly by themselves
};

// What that made of it, for a report: how long after their due time pictures were whole and went to the screen. Of those that were let wait where they had to, and of those that were not: with Pacing::Compare both are of one title.
class PacedSum {
public:
	struct Way {
		uint32_t pictures = 0;
		uint32_t in_time  = 0; // so many of them no more than TIGHT_US sooner or later than the one in the middle
		uint32_t half_us  = 0; // from the due time: in the middle, and all but one of 20
		uint32_t most_us  = 0;
	};
	static constexpr int64_t TIGHT_US = 2000;

	void Came(bool due) {
		m_whole++;
		m_due += due ? 1 : 0;
	}
	// Both from its due time, by one clock.
	void Shown(bool paced, int64_t whole_us, int64_t shown_us);
	void Waited(uint64_t us) { m_waited++, m_waited_us += us; }

	[[nodiscard]] bool Any() const { return m_due != 0; }
	[[nodiscard]] Way  AsShown(bool paced) const { return Of(m_shown[paced ? 1 : 0]); }
	[[nodiscard]] Way  AsWhole(bool paced) const { return Of(m_were_whole[paced ? 1 : 0]); }
	// For the report, each in a line of its own: how many there were, and what became of those that waited if they were early, or of the others. False: there were none of these.
	void Say(std::span<char> text) const;
	bool Say(bool paced, std::span<char> text) const;

private:
	static constexpr int64_t LEAST_US  = -20000; // (one may be here before the host's own screen has it)
	static constexpr int64_t BUCKET_US = 250;
	static constexpr size_t  BUCKETS   = 600;
	using Counts = std::array<uint32_t, BUCKETS>;

	static void Note(Counts& counts, int64_t us);
	static Way  Of(const Counts& counts);

	std::array<Counts, 2> m_shown      = {};
	std::array<Counts, 2> m_were_whole = {};
	uint32_t              m_whole      = 0;
	uint32_t              m_due        = 0;
	uint32_t              m_waited     = 0;
	uint64_t              m_waited_us  = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_PACER_H_
