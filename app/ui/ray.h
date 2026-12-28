#ifndef KYTYLINK_APP_UI_RAY_H_
#define KYTYLINK_APP_UI_RAY_H_

#include "app/ui/events.h"
#include "protocol/pose.h"

#include <array>
#include <vector>

namespace KytyLink {

// Where the pages hang in a headset: +x is their right, +y up, and they face +z.
struct Plane {
	Pose  centre;
	float width  = 0; // metres
	float height = 0;
};

// Where the aim (a ray along -z) meets the front of the plane, 0 to 1 from its left and from its top; outside of it when it passes by. False: it
// points away, along it or at its back.
bool RayOnPlane(const Pose& aim, const Plane& plane, float& x, float& y);

struct Hand {
	bool  there   = false; // tracked
	Pose  aim;
	bool  trigger = false;
	bool  back    = false; // B or Y
	float stick   = 0;     // up is positive
};

// Makes the pages' events from a headset's two controllers. One hand has the pointer. The other's first press only takes it over: nobody has seen yet
// where that hand points.
class RayPointer {
public:
	static constexpr size_t RIGHT = 1;

	void Take(const std::array<Hand, 2>& hands, const Plane& plane, std::vector<PageEvent>& out);

	[[nodiscard]] size_t Pointing() const { return m_hand; } // the one whose ray is to be drawn

private:
	std::array<Hand, 2> m_before;
	size_t              m_hand  = RIGHT;
	float               m_speed = 0;
	bool                m_on    = false;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_RAY_H_
