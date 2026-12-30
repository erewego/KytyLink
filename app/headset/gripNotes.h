#ifndef KYTYLINK_APP_HEADSET_GRIPNOTES_H_
#define KYTYLINK_APP_HEADSET_GRIPNOTES_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace KytyLink {

// What the grip of one controller tells while a hand rests on it, pulls it and presses it on, in a line for the report. No maker says at which values that is,
// and the mark from which a grip counts as pressed can only be chosen by it. Sums alone.
class GripNotes {
public:
	struct Grip {
		bool  feels   = false; // it can tell a finger that rests on it
		bool  touched = false;
		float value   = 0; // 0 to 1
		bool  stages  = false; // it has a second one
		bool  second  = false; // which is pressed
	};
	// Each refresh. True: enough was seen for the line. That is after it was held for a while, and then pulled, or pressed on where it can be.
	bool                      See(const Grip& now);
	[[nodiscard]] std::string Line() const;

private:
	static constexpr uint32_t LONG_ENOUGH = 300; // refreshes, about 3 s: how a hand rests on it shows only in time
	static constexpr uint32_t MOST_PULLS  = 10;  // without the second stage: it never comes
	static constexpr float    PULLED      = 0.5f;
	static constexpr float    LET_GO      = 0.4f;
	static constexpr float    LEAST       = 0.02f; // under it nobody holds one that feels nothing

	Grip                     m_last;
	std::array<uint32_t, 10> m_held    = {}; // refreshes at each tenth of the way, while it was held and not pressed on
	uint32_t                 m_pulls   = 0;
	uint32_t                 m_clicks  = 0;
	bool                     m_pulled  = false;
	bool                     m_felt    = false;
	float                    m_felt_at = 0; // the value when a finger was felt first,
	float                    m_most    = 0; // the largest,
	float                    m_on_at   = 0; // when the second stage was pressed last,
	float                    m_off_at  = 0; // and when it was let go
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_GRIPNOTES_H_
