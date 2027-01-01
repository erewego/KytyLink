#ifndef KYTYLINK_APP_HEADSET_OVERLAYPLACE_H_
#define KYTYLINK_APP_HEADSET_OVERLAYPLACE_H_

#include "app/headset/controllersNow.h"
#include "app/headset/headsetScreen.h"
#include "app/headset/poses.h"
#include "app/ui/data.h"
#include "protocol/overlay.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace KytyLink {

// Where the emulator's performance figures hang, if not in front of the title: below a controller, upright and turned to the player, or along a forearm, as a watch is. Both are seen only while the player
// looks there: the head points about that way, and they are turned to the eyes. The other hand has the mirror image, with lines that still read from left to right.
//
// While the emulator's menu is open the player can put them elsewhere: the other hand points at them, or is at them, its grip takes them, and where it is let go they stay, as the docked hand sees
// it. Its stick, pressed meanwhile, puts them back to where they were at first. What that hand does with them nobody else hears of.
class OverlayPlace {
public:
	// Where the player's head is and looks, from the seat.
	struct Look {
		Vector3 from  = {};
		Vector3 along = {0, 0, -1}; // of length 1
	};
	enum class Is : uint8_t {
		InView,  // in front of the title: that was chosen, or the controller is switched off or not there
		Hidden,  // nobody knows where the controller is, or the player does not look there
		AtHand
	};
	struct Now {
		Is     is      = Is::InView;
		size_t hand    = LEFT;
		Pose   at      = {}; // of its middle, as the grip sees it
		float  width_m = 0;
		float  height_m = 0;
		Pose   from_seat = {};        // AtHand: the same place, as it is seen from the seat,
		std::optional<Ray> ray = {};  // and that of the hand that points at them, to where it meets them
	};

	// For the picture of this refresh. `open`: they can be moved now.
	const Now& Step(const OverlayArea& area, bool open, const ControllersNow& controllers, const std::optional<Look>& look);
	// There is no picture of them.
	void Nothing() { m_now = {}; m_open = false; }

	// At the beginning of a refresh: takes out of `controllers` what the hand does that moves them. True: they have a new place, for Places.
	bool Take(ControllersNow& controllers);
	void Use(const FigurePlaces& places) { m_places = m_moves ? m_places : places; }
	[[nodiscard]] const FigurePlaces& Places() const { return m_places; }
	[[nodiscard]] bool                IsOpen() const { return m_open; } // a ray may be wanted

private:
	[[nodiscard]] std::optional<Pose>& Own() { return m_at == OverlayAt::LeftHand || m_at == OverlayAt::RightHand ? m_places.hand : m_places.sleeve; }
	[[nodiscard]] Pose                 Near(size_t hand) const; // the point of them that stays where it is, as its grip sees it

	FigurePlaces m_places;
	Now          m_now;             // the last one
	bool         m_open     = false;
	bool         m_squeezes = false; // the other hand
	bool         m_takes    = false; // and what it does is for them, until it lets go,
	bool         m_moves    = false; // and they go with it
	Pose         m_from;             // as its grip sees them

	OverlayAt m_at    = OverlayAt::InView;
	bool      m_looks = false; // at the wrist
	bool      m_off   = false; // the controller, when that was last known
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_OVERLAYPLACE_H_
