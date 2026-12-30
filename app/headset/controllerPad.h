#ifndef KYTYLINK_APP_HEADSET_CONTROLLERPAD_H_
#define KYTYLINK_APP_HEADSET_CONTROLLERPAD_H_

#include "app/headset/controllersNow.h"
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
class ControllerPad {
public:
	explicit ControllerPad(uint8_t number): m_number(number) {}

	// Each refresh. `events` are for the pages, and are of no use while they do not have the controllers.
	void Take(const ControllersNow& now, bool focused, const Plane& pages, uint64_t now_us, std::vector<PageEvent>& events);
	void Swap(bool is) { m_swap = is; } // Settings::swaps_buttons
	void ToTitle(bool to_title);
	// To the host what it does not know yet.
	void Serve(PadsLink& link);
	// The headset is not looked at any more: the pad is gone for the host as well.
	void Leave(PadsLink& link) {
		m_there = false;
		Serve(link);
	}
	bool TakeChord() { return m_title.TakeChord(); }

	[[nodiscard]] uint8_t Number() const { return m_number; }
	[[nodiscard]] bool    IsThere() const { return m_there; }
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

	static constexpr uint64_t GONE_US = 1000000; // both are off for so long: the pad is gone. While the headset's own menu is open it only rests

	[[nodiscard]] ControllersNow Meant(const ControllersNow& now);
	void     Point(const ControllersNow& now, const Plane& pages, std::vector<PageEvent>& events);
	void     Press(uint32_t held, const ControllersNow& now, std::vector<PageEvent>& events) const;
	uint32_t MenuButton(const ControllersNow& now);

	const uint8_t                 m_number;
	PadForTitle                   m_title;
	RayPointer                    m_pointer;
	std::array<bool, 2>           m_pulled = {}; // the triggers, for the pages
	std::optional<Ray>            m_ray;
	uint32_t                      m_held     = 0; // on the controllers
	uint32_t                      m_menu_is  = 0; // what the menu button was when it was pressed; 0: it is up
	bool                          m_swap     = false; // is wanted,
	bool                          m_swaps    = false; // and is so since none of the four was held
	bool                          m_to_title = false;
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
