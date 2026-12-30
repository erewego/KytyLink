#ifndef KYTYLINK_APP_PADS_SCREENFINGERS_H_
#define KYTYLINK_APP_PADS_SCREENFINGERS_H_

#include "app/pads/padForTitle.h"

#include <array>
#include <cstdint>

namespace KytyLink {

// Fingers on the title's picture are fingers on the pad's touch pad: where they are on the one they are on the other. A DualSense's can also be pressed, which a screen cannot: a tap does that. It is one only
// when the finger goes up again soon and where it came down; so the title has the touch at once, and the press follows it, at the same place and for long enough that a title that looks once with each
// picture sees it. One that stays where it came down presses after that time, and for as long as it is down, wherever it goes then: titles have things that are done by holding the touch pad pressed. Whatever moves
// before that is a swipe and presses nothing, nor does another finger that is down with it.
class ScreenFingers {
public:
	enum class Phase : uint8_t { Down, Moves, Up, Gone }; // Gone: taken away by the system, and no tap

	// The picture's place, in parts of the window. Empty: there is none for fingers.
	struct Picture {
		float x = 0, y = 0, width = 0, height = 0;

		bool operator==(const Picture&) const = default;
	};

	static constexpr float    TAP       = 0.02f;  // a finger that moves further is no tap (as on the pages)
	static constexpr uint64_t TAP_US    = 500000; // one that stays longer holds the pad pressed
	static constexpr uint64_t PRESS_US  = 100000; // three pictures of a title with 30 in a second

	// The place in parts of the window. `finger`: any number but 0.
	void Take(Phase phase, uint32_t finger, float x, float y, const Picture& picture, uint64_t now_us, PadForTitle& to);
	void Tick(uint64_t now_us, PadForTitle& to);
	// The title has the pad no more, or it is another one: a finger that is still down is none until it comes down again.
	void LetGo(PadForTitle& to);
	[[nodiscard]] bool IsUsed() const; // a finger is down, or a press lasts

private:
	struct Finger {
		uint32_t id      = 0; // 0: none is down here
		bool     moved   = false;
		float    x       = 0; // where it came down, and where it is, on the touch pad
		float    y       = 0;
		float    at_x    = 0;
		float    at_y    = 0;
		uint64_t since   = 0;
		uint64_t pressed = 0; // until then; 0: it is not; HOLDS: as long as it is down
	};

	static constexpr uint64_t HOLDS = UINT64_MAX;

	void Release(size_t i, PadForTitle& to);

	std::array<Finger, 2> m_fingers;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_SCREENFINGERS_H_
