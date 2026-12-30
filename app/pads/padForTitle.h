#ifndef KYTYLINK_APP_PADS_PADFORTITLE_H_
#define KYTYLINK_APP_PADS_PADFORTITLE_H_

#include "protocol/pads.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace KytyLink {

// With Settings::swaps_buttons: the button that has the other's meaning.
constexpr PadButton Swapped(PadButton b) {
	switch (b) {
		case PadButton::South: return PadButton::East;
		case PadButton::East: return PadButton::South;
		case PadButton::West: return PadButton::North;
		case PadButton::North: return PadButton::West;
		default: return b;
	}
}

// What the title gets to see of one pad. It is told all that happens on it, and holds back what is not for the title: everything while the pages have
// the pads, a button that was held at that time until it is pressed anew, and the chord.
//
// The chord opens the app's own panel: Share pressed while both shoulders are held. Every pad has these three, also behind Steam Input. The emulator's menu
// opens by PS, or Share and Options together: so with one of those held it is no chord, and Share never reaches the title or the emulator by it. (Both
// sticks pressed, as others have it, is a move in many titles.) While the pages have the pads it is none either.
class PadForTitle {
public:
	void Button(PadButton b, bool down);
	void Touch(size_t finger, bool down, uint16_t x, uint16_t y);
	// The same touch pad from the screen (ScreenFingers). Of a finger of either, whoever came first has the place until he goes up. False: it is taken, or the title does not have the pad.
	bool ScreenTouch(size_t finger, bool down, uint16_t x, uint16_t y);
	void ScreenPress(bool down);
	void Sticks(const std::array<int16_t, 4>& sticks);
	void Triggers(const std::array<uint16_t, 2>& triggers);
	void Moved(const PadState::Motion& motion);
	void NoMotion() { m_state.motion.reset(); } // nothing comes from its sensor
	void Has(const std::optional<PadState::Battery>& battery) { m_state.battery = battery; }

	void ToTitle(bool to_title);
	// For another connection: presses count from 0 on.
	void Restart();

	[[nodiscard]] const PadState& State() const { return m_state; }
	bool                          TakeChord() { return std::exchange(m_chord, false); }

private:
	static constexpr uint16_t TRIGGER_FREE = 3000; // under this it is let go

	[[nodiscard]] bool IsDown(PadButton b) const { return (m_down >> static_cast<uint32_t>(b) & 1u) != 0; }
	void               LetGo();

	PadState                m_state;
	bool                    m_to_title      = false;
	bool                    m_chord         = false;
	uint32_t                m_down          = 0; // on the pad itself, as all that follows
	std::array<bool, 2>     m_touched       = {};
	std::array<bool, 2>     m_by_screen     = {}; // the place is the screen's
	bool                    m_screen_press  = false;
	bool                    m_given         = false; // when that began the title had the touch pad pressed already
	std::array<int16_t, 4>  m_sticks        = {};
	std::array<uint16_t, 2> m_triggers      = {};
	std::array<bool, 2>     m_trigger_waits = {}; // until it is let go
};

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_PADFORTITLE_H_
