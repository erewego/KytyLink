#ifndef KYTYLINK_APP_HEADSET_TRACKPAD_H_
#define KYTYLINK_APP_HEADSET_TRACKPAD_H_

#include "protocol/pads.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace KytyLink {

inline constexpr auto NO_BUTTON = PadButton {PAD_BUTTONS};

// What a trackpad stands in for, on controllers that lack a stick or buttons. A press is one of three, by where the finger is: its lower part, its upper
// part, and the middle, which is all of the rest.
struct TrackpadRule {
	bool                     stick  = false; // while a finger is on it, it is the stick as well: all of it at the border of the middle, so that a middle press goes with a full push
	float                    middle = 0;     // how far the middle goes from the centre; the rim is at 1. More than 2: there is nothing else
	float                    steep  = 0;     // the lower and the upper part are where |y| is at least so many times |x|. 0: they are halves, 1: quarters
	std::array<PadButton, 2> middle_is = {NO_BUTTON, NO_BUTTON}; // on the left and on the right hand
	std::array<PadButton, 2> lower_is  = {NO_BUTTON, NO_BUTTON};
	std::array<PadButton, 2> upper_is  = {NO_BUTTON, NO_BUTTON};
};

// A trackpad and the finger on it.
class Trackpad {
public:
	struct Finger {
		bool  on    = false;
		float x     = 0; // -1 to 1, right is positive
		float y     = 0; // up is positive
		float press = 0; // 0 to 1; one that only clicks says 0 or 1
	};
	struct Is {
		float     stick_x = 0;
		float     stick_y = 0;
		PadButton button  = NO_BUTTON;
	};

	Is Take(const TrackpadRule& rule, size_t hand, const Finger& finger, int64_t now_ns);

private:
	enum class Part : uint8_t { Middle, Lower, Upper };

	[[nodiscard]] static Part PartAt(const TrackpadRule& rule, float x, float y);

	bool                m_on = false;
	std::optional<Part> m_pressed; // where it was when it went down: that is what the press is until it ends, wherever the finger slides
	// The finger came down, and may be about to press: until that is known the stick is at rest.
	bool    m_rests    = false;
	bool    m_did      = false; // it pressed: now only a finger that moves from there steers
	int64_t m_since_ns = 0;
	float   m_from_x   = 0;
	float   m_from_y   = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_TRACKPAD_H_
