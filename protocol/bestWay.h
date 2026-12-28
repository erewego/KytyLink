#ifndef KYTYLINK_PROTOCOL_BESTWAY_H_
#define KYTYLINK_PROTOCOL_BESTWAY_H_

#include <cstdint>
#include <optional>

namespace KytyLink {

// Whether the way from the other end has become longer. The two clocks have nothing to do with each other and run apart, so the time that a datagram
// seems to have taken does not say it: a clock that is a little faster looks like a way that gets longer little by little. The way there and back,
// measured with one clock, does: the way here cannot have grown by more than both together.
//
// Fed with the connection's own pings, which go on when there is nothing else to send. The way that counts is the shortest there was in the whole
// life of the connection. One caller at a time.
class BestWay {
public:
	// A question of ours that went out at `asked_us` came back at `now_us`; the other end answered it when its clock said `answered_us`.
	void Note(uint64_t now_us, uint64_t asked_us, uint64_t answered_us);

	// Our clock at the arrival less theirs at the sending, for something that would come now by the shortest way. None: not known yet.
	[[nodiscard]] std::optional<int64_t> Trip() const { return m_any ? std::optional(m_trip) : std::nullopt; }

private:
	// Of each window the exchange with the shortest way there and back counts, the others had to wait somewhere.
	static constexpr uint64_t WINDOW_US = 5000000;
	static constexpr int64_t  MOST_US   = 60000000;  // an answer that took longer says nothing
	static constexpr int64_t  UNREST_US = 500;       // by so much two such exchanges differ for no reason
	static constexpr uint64_t LEARN_US  = 20000000;  // after so long that hardly matters for how fast the clocks run apart
	static constexpr uint64_t LONG_US   = 600000000; // and a clock may be set to run faster or slower

	struct Exchange {
		uint64_t at    = 0; // our clock
		int64_t  trip  = 0; // of the answer, on the two clocks
		int64_t  round = 0; // there and back
	};
	// A trip that the best way can have had when this exchange was made, the nearest one to `trip`.
	[[nodiscard]] int64_t Possible(const Exchange& e, int64_t trip) const;
	// What the clocks did between two exchanges.
	[[nodiscard]] int64_t Clocks(const Exchange& from, const Exchange& to) const;
	void                  EndWindow();

	bool     m_any        = false;
	int64_t  m_best_round = 0;
	double   m_apart      = 0; // the clocks run apart by so many us in one
	uint64_t m_since      = 0;
	Exchange m_lately;    // of this window
	Exchange m_before;    // of the one before it
	int64_t  m_trip = 0;  // what the best way's trip was then
	Exchange m_from;      // an earlier one, since when the way has hardly changed
	int64_t  m_from_trip = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_BESTWAY_H_
