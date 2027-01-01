#ifndef KYTYLINK_APP_HEADSET_OVERLAYPLACE_H_
#define KYTYLINK_APP_HEADSET_OVERLAYPLACE_H_

#include "app/headset/controllersNow.h"
#include "app/headset/poses.h"
#include "protocol/overlay.h"

#include <cstddef>
#include <optional>

namespace KytyLink {

// Where the emulator's performance figures hang, if not in front of the title. Both places are on the side of the back of the hand, and the lines run towards the hand: with the palm down, the
// controller or the arm lies across in front of the player, and reads from left to right. The other hand has the mirror image.
class OverlayPlace {
public:
	// Where the player's head is and looks, from the seat.
	struct Look {
		Vector3 from  = {};
		Vector3 along = {0, 0, -1}; // of length 1
	};
	enum class Is : uint8_t {
		InView,  // in front of the title: that was chosen, or the controller is switched off or not there
		Hidden,  // nobody knows where the controller is, or the player does not look at the wrist
		AtHand
	};
	struct Now {
		Is     is      = Is::InView;
		size_t hand    = LEFT;
		Pose   at      = {}; // of its middle, as the grip sees it
		float  width_m = 0;
	};

	// `width_mm`: OverlayArea's.
	Now Step(OverlayAt at, uint32_t width_mm, const ControllersNow& controllers, const std::optional<Look>& look);

private:
	OverlayAt m_at    = OverlayAt::InView;
	bool      m_looks = false; // at the wrist
	bool      m_off   = false; // the controller, when that was last known
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_OVERLAYPLACE_H_
