#ifndef KYTYLINK_APP_HEADSET_CONTROLLERPAD_H_
#define KYTYLINK_APP_HEADSET_CONTROLLERPAD_H_

#include "app/headset/controllersNow.h"
#include "app/headset/handMotion.h"
#include "app/headset/headsetScreen.h"
#include "app/pads/padForTitle.h"
#include "app/padsLink.h"
#include "app/ui/events.h"
#include "app/ui/ray.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace KytyLink {

// The headset's two controllers: for the title one pad of the protocol's, for the pages a pointer whose buttons do what a pad's do.
//
// Controllers with a single menu button have two more things on it, because titles need them: with the right stick pressed it is Share, and with both grips
// held the app's own panel. With the left stick pressed it opens the emulator's menu. That is the emulator's own rule, for which it has to hear of both, in
// either order: so the app makes nothing else of it. Where there is a View button that one is Share, and Share with both shoulders held opens the panel, as
// on any pad.
//
// Its gyro is one of the two, never both: which, the player says (Settings::gyro_hand).
//
// Where the menu button does not arrive (ControllersNow::no_menu) both sticks, pressed at once, are Options, and with a grip held what that button is with the
// stick on its side: with the right one Share, with the left one the emulator's menu, with both the panel. The stick that is down first has been given to the title by
// then, for whoever only presses that one is not to wait for it.
class ControllerPad {
public:
	explicit ControllerPad(uint8_t number): m_number(number) {}

	// Each refresh. `events` are for the pages, and are of no use while they do not have the controllers.
	void Take(const ControllersNow& now, bool focused, const Plane& pages, uint64_t now_us, std::vector<PageEvent>& events);
	void Swap(bool is) { m_swap = is; } // Settings::swaps_buttons
	// The hand whose turning is the pad's. None: it lies still, as for a title in VR, which has the controllers themselves.
	void Gyro(std::optional<size_t> hand) { m_gyro = hand; }
	void ToTitle(bool to_title);
	// To the host what it does not know yet.
	void Serve(PadsLink& link);
	// The headset is not looked at any more: the pad is gone for the host as well.
	void Leave(PadsLink& link) {
		m_there = false;
		Serve(link);
	}
	bool TakeChord() { return m_title.TakeChord(); }
	bool TakeHeld(uint64_t now_us); // as SdlEvents::TakeHeld

	[[nodiscard]] uint8_t Number() const { return m_number; }
	[[nodiscard]] bool    IsThere() const { return m_there; }
	[[nodiscard]] const PanelWay& ToPanel() const { return m_to_panel; }
	[[nodiscard]] const std::string& Profile() const { return m_profile; } // OpenXR's name of their kind
	// The ray of the hand that has the pointer: to the page, or a little way ahead when it points past it.
	[[nodiscard]] const std::optional<Ray>& Pointing() const { return m_ray; }

private:
	// Of one hand, as it was seen last.
	struct Parts {
		uint32_t buttons = 0;
		uint32_t feels   = 0;
		GripKind grip    = GripKind::Unknown;
	};

	PanelWay m_to_panel;

	static constexpr uint64_t AT_ONCE_US = 250000; // both sticks: who runs with one pressed and then presses the other means these two
	static constexpr uint64_t GONE_US = 1000000; // both are off for so long: the pad is gone. While the headset's own menu is open it only rests

	[[nodiscard]] ControllersNow Meant(const ControllersNow& now);
	void     Turn(const ControllersNow& now, uint64_t now_us);
	void     Point(const ControllersNow& now, const Plane& pages, std::vector<PageEvent>& events);
	void     Press(uint32_t held, const ControllersNow& now, std::vector<PageEvent>& events) const;
	uint32_t MenuButton(const ControllersNow& now);
	uint32_t BothSticks(uint32_t held, bool stand_in, uint64_t now_us);

	const uint8_t                 m_number;
	PadForTitle                   m_title;
	RayPointer                    m_pointer;
	std::array<bool, 2>           m_pulled = {}; // the triggers, for the pages
	std::optional<Ray>            m_ray;
	uint32_t                      m_held     = 0; // on the controllers
	uint64_t                      m_options  = 0; // since when Options is held; 0: it is not, or it was taken
	uint32_t                      m_menu_is  = 0; // what the menu button was when it was pressed; 0: it is up
	uint64_t                      m_stick_at = 0; // since when one of the sticks is pressed; 0: neither is
	bool                          m_both     = false; // they stand for the menu button, until both are let go:
	uint32_t                      m_both_are = 0;     // for these buttons, while both are pressed
	bool                          m_swap     = false; // is wanted,
	bool                          m_swaps    = false; // and is so since none of the four was held
	bool                          m_to_title = false;
	std::optional<size_t>         m_gyro     = RIGHT;
	HandMotion                    m_hand_motion;
	PadState::Motion              m_motion;
	bool                          m_rested   = false; // m_motion is that of a pad that lies still, and stays as it is
	std::array<Parts, 2>          m_parts       = {};
	std::array<uint32_t, 2>       m_felt        = {};
	std::array<uint16_t, 2>       m_grips       = {};
	std::array<uint16_t, 2>       m_seconds     = {}; // their second stages
	std::array<bool, 2>           m_grip_waits  = {}; // until it is let go
	bool                          m_there = false;
	uint64_t                      m_seen_at    = 0;
	std::string                   m_profile;
	uint32_t                      m_connection = 0;
	std::optional<PadDescription> m_told; // none: the host does not know it
	std::optional<PadState>       m_sent;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_CONTROLLERPAD_H_
