#ifndef KYTYLINK_APP_PADS_FINGERMOUSE_H_
#define KYTYLINK_APP_PADS_FINGERMOUSE_H_

#include <cstdint>

namespace KytyLink {

// Tells a finger from a mouse where the system makes a mouse of the fingers and does not say so: gamescope, unless the player has chosen "Touchscreen Native Support" in Steam. No other system does; there SDL
// has the fingers themselves, and this is not used (Begin).
//
// A finger's pointer is nowhere until it is put down: it jumps there and the button goes down with it, in one go. A mouse has to be moved there first, in many small steps. Whoever has been a finger stays one
// until the pointer moves with no button down, so that a second tap at the same place, which moves nothing, is one too.
class FingerMouse {
public:
	enum class Is : uint8_t { Mouse, Begins, Moves, Ends, Gone }; // Gone: it was not seen to end

	void Begin(bool may) { *this = {}, m_may = may; }

	// Everything that the mouse does, as it comes. The place in parts of the window. `held`: the left button is down.
	Is Moved(float x, float y, bool held, uint64_t at_us);
	Is Button(bool left, bool down, float x, float y, uint64_t at_us);

private:
	static constexpr float    JUMP        = 0.02f;  // a hand that shakes as it clicks moves less
	static constexpr uint64_t REST_US     = 100000; // of the pointer before it: a mouse on its way tells every few milliseconds
	static constexpr uint64_t TOGETHER_US = 30000;  // both are sent at once, but the window's loop may fetch one with each of two frames

	bool     m_may     = false;
	bool     m_finger  = false; // whoever pressed last
	bool     m_down    = false;
	bool     m_moved   = false; // with no button down, and nothing was pressed since
	bool     m_jumped  = false; // by that, once and far
	bool     m_known   = false; // where it is:
	float    m_x       = 0;
	float    m_y       = 0;
	uint64_t m_moved_at = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_FINGERMOUSE_H_
