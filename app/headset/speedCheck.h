#ifndef KYTYLINK_APP_HEADSET_SPEEDCHECK_H_
#define KYTYLINK_APP_HEADSET_SPEEDCHECK_H_

#include "app/headset/poses.h"

#include <array>
#include <cstdint>
#include <string>

namespace KytyLink {

// Whether the speeds that a headset's runtime gives for a thing agree with how its place changes, while it really moves. Not all do: some give them in the thing's
// own axes and not in those of where it is seen from, or give zero and call it valid. Sums alone.
class SpeedCheck {
public:
	struct Now {
		double  at_s = 0; // the time that all of it is for
		Pose    pose;     // seen from something that rests, as the speeds
		Vector3 speed    = {}; // m/s
		Vector3 turning  = {}; // rad/s, about these axes
		bool    placed   = false; // the place is seen and its speed is given, and
		bool    turned   = false; // the same for how it is turned
	};
	// Each refresh. Once for the speed and once for the turning speed a line, when enough was seen of it; else they are empty.
	std::array<std::string, 2> See(const Now& now);
	// What it is seen from has moved.
	void Forget() { m_knows = false; }
	// Enough was seen, and the turning speed cannot be used as it is given.
	[[nodiscard]] bool TurnsWrong() const { return m_turn.done && !m_turn.IsRight(); }
	// The same, and it can.
	[[nodiscard]] bool TurnsRight() const { return m_turn.done && m_turn.IsRight(); }
	[[nodiscard]] bool IsDone() const { return m_place.done && m_turn.done; }

private:
	// Of one of the two. Each time counts alike, however fast it was: so one leap from place to place does not decide.
	struct Sums {
		std::array<std::array<float, 3>, 3> both = {}; // the way it went times what was given, each axis by each
		float                   own    = 0;  // the same if what was given is in the thing's own axes
		float                   given  = 0;  // the square of that
		uint32_t                count  = 0;
		std::array<uint32_t, 3> along  = {}; // how often it went mainly along each axis
		bool                    done   = false;

		bool                      Add(const Vector3& went, const Vector3& given_now, const Vector3& given_own);
		[[nodiscard]] float       Fits(float sum) const; // 1: it is the same way, -1: the opposite
		[[nodiscard]] float       Size() const; // of what was given, as a part of what was so
		[[nodiscard]] bool        IsRight() const;
		[[nodiscard]] std::string Verdict() const;
	};

	static constexpr double   APART_S    = 0.03;  // so far apart are the two that are compared: between two refreshes too little changes
	static constexpr double   TOO_LONG_S = 0.15;
	static constexpr float    MOVES      = 0.25f; // m/s
	static constexpr float    TURNS      = 0.8f;  // rad/s
	static constexpr uint32_t EACH       = 6;     // times along each axis are enough, or
	static constexpr uint32_t MOST       = 150;   // so many in all: about 5 s of moving

	bool m_knows = false;
	Now  m_before;
	Sums m_place;
	Sums m_turn;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_SPEEDCHECK_H_
