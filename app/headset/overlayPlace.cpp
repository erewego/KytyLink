#include "app/headset/overlayPlace.h"

#include <cmath>
#include <numbers>

namespace KytyLink {

namespace {

// By the grip's own directions (OpenXR's grip pose): z goes out at the lower end of what is held, y from the fingers to the wrist, and x to the side, out of the left palm and into the right one.
struct Hold {
	float from_m;  // from the middle of the hand to the end of the figures that is nearest to it: that one stays where it is, however wide they are
	float out_m;   // and so far out from there
	float raised;  // degrees from z to y, the way along which they lie: a forearm is not in line with what the hand holds
	float leans;   // degrees from straight out of the back of the hand towards the wrist, where the eyes are
	bool  watch;   // only seen when the player looks there as at a watch
};
// The handle ends 5 cm behind the middle of the hand, and the figures begin a little before that.
constexpr Hold HANDLE = {.from_m = 0.035f, .out_m = 0.025f, .raised = 0, .leans = 30, .watch = false};
constexpr Hold WRIST  = {.from_m = 0.06f, .out_m = 0.045f, .raised = 40, .leans = 0, .watch = true};
constexpr float WIDTH_M    = 0.20f; // when the host does not say
constexpr float WRIST_AT_M = 0.10f; // from the middle of the hand: what the player has to look at

// In degrees: how far from the middle of the view the wrist may be, and how much its back may be turned away from the eyes. Once it is seen a little more, so that it does not flicker at the
// edge. In nine minutes of play with a controller in each hand the back of the wrist was never turned less than 57 degrees away.
constexpr float LOOKS_WITHIN = 25, LOOKS_UNTIL = 33;
constexpr float FACES_WITHIN = 40, FACES_UNTIL = 50;

float Radians(float degrees) {
	return degrees * std::numbers::pi_v<float> / 180;
}

float Dot(const Vector3& a, const Vector3& b) {
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// `middle_m`: from the middle of the hand, along the way.
Pose PlaceOf(const Hold& hold, size_t hand, float middle_m) {
	const float   side = hand == LEFT ? 1.0f : -1.0f;
	const float   up = std::sin(Radians(hold.raised)), back = std::cos(Radians(hold.raised));
	const float   out = std::cos(Radians(hold.leans)), lean = std::sin(Radians(hold.leans));
	const Vector3 front = {-side * out, back * lean, -up * lean};
	const Vector3 right = {0, -side * up, -side * back}; // the lines' direction
	const Vector3 above = {front[1] * right[2] - front[2] * right[1], front[2] * right[0] - front[0] * right[2], front[0] * right[1] - front[1] * right[0]};
	return {FromAxes(right, above, front), {front[0] * hold.out_m, up * middle_m + front[1] * hold.out_m, back * middle_m + front[2] * hold.out_m}};
}

bool LooksAt(const OverlayPlace::Look& look, const Pose& wrist, bool already) {
	Vector3     to     = {wrist.position[0] - look.from[0], wrist.position[1] - look.from[1], wrist.position[2] - look.from[2]};
	const float length = std::sqrt(Dot(to, to));
	if (length <= 0) {
		return false;
	}
	for (float& v: to) {
		v /= length;
	}
	return Dot(look.along, to) >= std::cos(Radians(already ? LOOKS_UNTIL : LOOKS_WITHIN)) &&
	       -Dot(Turned(wrist.orientation, {0, 0, 1}), to) >= std::cos(Radians(already ? FACES_UNTIL : FACES_WITHIN));
}

} // namespace

OverlayPlace::Now OverlayPlace::Step(OverlayAt at, uint32_t width_mm, const ControllersNow& controllers, const std::optional<Look>& look) {
	if (at != m_at) {
		*this = {};
		m_at  = at;
	}
	if (at == OverlayAt::InView || at >= OverlayAt::Count) {
		return {};
	}
	const size_t hand = at == OverlayAt::LeftHand || at == OverlayAt::LeftSleeve ? LEFT : RIGHT;
	const Hold&  hold = at == OverlayAt::LeftHand || at == OverlayAt::RightHand ? HANDLE : WRIST;
	const auto&  held = controllers.hands[hand];
	m_off             = controllers.asked ? !held.there : m_off; // (the headset's own menu has them, and nobody can say)
	if (m_off) {
		return {};
	}
	const float  wide = width_mm != 0 ? static_cast<float>(width_mm) / 1000 : WIDTH_M;
	Now now {.is = Is::Hidden, .hand = hand, .at = PlaceOf(hold, hand, hold.from_m + wide / 2), .width_m = wide};
	m_looks = held.grip && (!hold.watch || (look && LooksAt(*look, Joined(*held.grip, PlaceOf(hold, hand, WRIST_AT_M)), m_looks)));
	now.is  = m_looks ? Is::AtHand : Is::Hidden;
	return now;
}

} // namespace KytyLink
