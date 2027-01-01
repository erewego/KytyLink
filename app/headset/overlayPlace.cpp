#include "app/headset/overlayPlace.h"

#include <cmath>
#include <numbers>

namespace KytyLink {

namespace {

// By the grip's own directions (OpenXR's grip pose): z goes out at the lower end of what is held, and x to the side, away from the left palm.
struct Hold {
	float along_m; // from the middle of the hand to that of the figures
	float out_m;   // and so far out from there, towards the eyes
	float raised;  // degrees from z to the way along which they lie, towards the thumb's side: a forearm is not in line with what the hand holds
	float leans;   // degrees from the side upwards: the eyes are above the hand
	float width_m;
	bool  glance;  // only seen when the player looks there
};
constexpr Hold BELOW  = {.along_m = 0.15f, .out_m = 0.01f, .raised = 0, .leans = 35, .width_m = 0.20f, .glance = false};
constexpr Hold SLEEVE = {.along_m = 0.19f, .out_m = 0.045f, .raised = 45, .leans = 50, .width_m = 0.18f, .glance = true};

// In degrees: how far from the middle of the view it may be, and how much it may be turned away. Once it is seen a little more, so that it does not flicker at the edge.
constexpr float LOOKS_WITHIN = 30, LOOKS_UNTIL = 38;
constexpr float FACES_WITHIN = 55, FACES_UNTIL = 65;

float Radians(float degrees) {
	return degrees * std::numbers::pi_v<float> / 180;
}

float Dot(const Vector3& a, const Vector3& b) {
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Pose PlaceOf(const Hold& hold, size_t hand) {
	const float   side = hand == LEFT ? 1.0f : -1.0f;
	const float   up = std::sin(Radians(hold.raised)), back = std::cos(Radians(hold.raised));
	const float   out = std::cos(Radians(hold.leans)), lean = std::sin(Radians(hold.leans));
	const Vector3 front = {side * out, back * lean, -up * lean};
	const Vector3 right = {0, -side * up, -side * back}; // the lines' direction
	const Vector3 above = {front[1] * right[2] - front[2] * right[1], front[2] * right[0] - front[0] * right[2], front[0] * right[1] - front[1] * right[0]};
	return {FromAxes(right, above, front), {front[0] * hold.out_m, up * hold.along_m + front[1] * hold.out_m, back * hold.along_m + front[2] * hold.out_m}};
}

bool LooksAt(const OverlayPlace::Look& look, const Pose& figures, bool already) {
	Vector3     to     = {figures.position[0] - look.from[0], figures.position[1] - look.from[1], figures.position[2] - look.from[2]};
	const float length = std::sqrt(Dot(to, to));
	if (length <= 0) {
		return false;
	}
	for (float& v: to) {
		v /= length;
	}
	return Dot(look.along, to) >= std::cos(Radians(already ? LOOKS_UNTIL : LOOKS_WITHIN)) &&
	       -Dot(Turned(figures.orientation, {0, 0, 1}), to) >= std::cos(Radians(already ? FACES_UNTIL : FACES_WITHIN));
}

} // namespace

OverlayPlace::Now OverlayPlace::Step(OverlayAt at, const ControllersNow& controllers, const std::optional<Look>& look) {
	if (at != m_at) {
		*this = {};
		m_at  = at;
	}
	if (at == OverlayAt::InView || at >= OverlayAt::Count) {
		return {};
	}
	const size_t hand = at == OverlayAt::LeftHand || at == OverlayAt::LeftSleeve ? LEFT : RIGHT;
	const Hold&  hold = at == OverlayAt::LeftHand || at == OverlayAt::RightHand ? BELOW : SLEEVE;
	const auto&  held = controllers.hands[hand];
	m_off             = controllers.asked ? !held.there : m_off; // (the headset's own menu has them, and nobody can say)
	if (m_off) {
		return {};
	}
	Now now {.is = Is::Hidden, .hand = hand, .at = PlaceOf(hold, hand), .width_m = hold.width_m};
	m_looks = held.grip && (!hold.glance || (look && LooksAt(*look, Joined(*held.grip, now.at), m_looks)));
	now.is  = m_looks ? Is::AtHand : Is::Hidden;
	return now;
}

} // namespace KytyLink
