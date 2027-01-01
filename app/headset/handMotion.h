#ifndef KYTYLINK_APP_HEADSET_HANDMOTION_H_
#define KYTYLINK_APP_HEADSET_HANDMOTION_H_

#include "app/headset/controllersNow.h"
#include "app/headset/poses.h"
#include "protocol/pads.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace KytyLink {

// What the sensors of a pad would say if it lay in the hand as a headset's controller points.
//
// A pad's axes are SDL's: x to the right, y up out of its face, z towards the player. Those of OpenXR's aim are the same ones, and both are right-handed, so that a pad with its front where the controller points has the aim's axes as they are.
// The turning is the change of where it points since the last look, and not the speed that OpenXR gives with the place: a Steam Frame's says another turning of both controllers than theirs, and others have given zero and called it valid.
// A title adds it up, so that its aim is where the controller is, and does not drift.
//
//   the controller's front goes    the pad's gyro    the title's aim goes
//   up                             x, positive       up
//   down                           x, negative       down
//   left                           y, positive       left
//   right                          y, negative       right
//   its upper side goes
//   left                           z, positive       (a steering wheel to the left)
//   right                          z, negative       (to the right)
//
// Acceleration is gravity alone: 9.8 m/s2 along what is up, as a pad says it at rest. OpenXR gives no acceleration, and how much the change of its speeds from one refresh to the next trembles nobody has measured with a real headset. A title
// that takes gravity from it would tremble too. So a title does not feel a controller that is shaken.
class HandMotion {
public:
	// Each refresh, for both hands: so either can be asked for at any time.
	void Take(const ControllersNow& now, uint64_t now_us);

	// With its own time. A hand that is not seen does not turn, and gravity is where it was last. `rests`: it does not turn, whatever it does.
	[[nodiscard]] PadState::Motion Of(size_t hand, bool rests) const;

private:
	static constexpr float   GRAVITY  = 9.80665f;
	static constexpr float   MOST     = 35;     // rad/s: so far goes a pad's own sensor. What is more is no hand but a place that was found anew
	static constexpr int64_t BREAK_NS = 100000000; // so long without a look: nothing is known of the time between

	struct Hand {
		bool                 knows    = false; // where it points, at the last look
		std::array<float, 4> points   = {0, 0, 0, 1};
		Vector3              turning  = {};
		Vector3              pulls_up = {0, GRAVITY, 0};

		void Take(const ControllersNow::Hand& now, float went_s, bool other_seat);
	};

	std::array<Hand, 2> m_hands;
	// The time of what was seen last, and a clock that goes on by it: and by the app's when the headset says none, as while it rests.
	int64_t  m_seen_ns = 0; // 0: none was said
	uint64_t m_now_us  = 0;
	uint64_t m_at_us   = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_HANDMOTION_H_
