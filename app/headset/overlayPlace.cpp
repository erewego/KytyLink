#include "app/headset/overlayPlace.h"

#include <cmath>
#include <numbers>
#include <utility>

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
constexpr float WATCH_M    = 0.04f; // from their end at the hand: what the player has to look at

constexpr float PULLED = 0.6f, LET_GO = 0.4f; // the grip that moves them
constexpr float BESIDE_M = 0.015f; // a ray may miss them by so much: the bar is hardly higher than a finger
constexpr float TOUCH_M  = 0.07f;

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

// Where their end at the hand is, as the left grip sees it.
Pose FirstPlace(const Hold& hold) {
	const float   up = std::sin(Radians(hold.raised)), back = std::cos(Radians(hold.raised));
	const float   out = std::cos(Radians(hold.leans)), lean = std::sin(Radians(hold.leans));
	const Vector3 front = {-out, back * lean, -up * lean};
	const Vector3 right = {0, -up, -back}; // the lines' direction
	const Vector3 above = {front[1] * right[2] - front[2] * right[1], front[2] * right[0] - front[0] * right[2], front[0] * right[1] - front[1] * right[0]};
	return {FromAxes(right, above, front), {front[0] * hold.out_m, up * hold.from_m + front[1] * hold.out_m, back * hold.from_m + front[2] * hold.out_m}};
}

// The same at the other hand, with lines that still read from left to right.
Pose Mirrored(const Pose& p) {
	return {{p.orientation[0], -p.orientation[1], -p.orientation[2], p.orientation[3]}, {-p.position[0], p.position[1], p.position[2]}};
}

// So far away from the hand along the lines: at the left one their right end is the near one.
Pose Along(const Pose& near, size_t hand, float away_m) {
	return Joined(near, {{0, 0, 0, 1}, {hand == LEFT ? -away_m : away_m, 0, 0}});
}

const Pose& AimOf(const ControllersNow::Hand& hand) {
	return hand.aim ? *hand.aim : *hand.grip;
}

// Where the hand's ray meets them.
std::optional<Vector3> Meets(const ControllersNow::Hand& hand, const Plane& figures) {
	float x = 0, y = 0;
	if (!RayOnPlane(AimOf(hand), figures, x, y)) {
		return std::nullopt;
	}
	const float across = (x - 0.5f) * figures.width, up = (0.5f - y) * figures.height;
	if (std::abs(across) > figures.width / 2 + BESIDE_M || std::abs(up) > figures.height / 2 + BESIDE_M) {
		return std::nullopt;
	}
	return Joined(figures.centre, {{0, 0, 0, 1}, {across, up, 0}}).position;
}

// The hand is at them, on whichever side.
bool Touches(const ControllersNow::Hand& hand, const Plane& figures) {
	const auto at = Joined(Inverse(figures.centre), *hand.grip).position;
	return std::abs(at[0]) < figures.width / 2 + TOUCH_M && std::abs(at[1]) < figures.height / 2 + TOUCH_M && std::abs(at[2]) < TOUCH_M;
}

constexpr uint32_t Bit(PadButton b) {
	return 1u << static_cast<uint32_t>(b);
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

Pose OverlayPlace::Near(size_t hand) const {
	const bool  handle = m_at == OverlayAt::LeftHand || m_at == OverlayAt::RightHand;
	const auto& own    = handle ? m_places.hand : m_places.sleeve;
	const Pose  near   = own ? *own : FirstPlace(handle ? HANDLE : WRIST);
	return hand == LEFT ? near : Mirrored(near);
}

bool OverlayPlace::Take(ControllersNow& controllers) {
	auto&         mover    = controllers.hands[1 - m_now.hand];
	const auto&   base     = controllers.hands[m_now.hand];
	const uint32_t shoulder = Bit(m_now.hand == LEFT ? PadButton::RightShoulder : PadButton::LeftShoulder), stick = Bit(m_now.hand == LEFT ? PadButton::RightStick : PadButton::LeftStick);
	const bool    squeezes = mover.there && mover.squeeze > (m_squeezes ? LET_GO : PULLED);
	const bool    begins   = !std::exchange(m_squeezes, squeezes) && squeezes;
	const bool    was      = m_moves;
	bool          at_them  = false;
	m_now.ray.reset();
	m_moves = m_moves && squeezes && m_open;
	m_takes = m_takes && (squeezes || (controllers.held & shoulder) != 0);
	if (m_open && m_now.is == Is::AtHand && mover.there && mover.grip && base.grip) {
		const Plane now {.centre = Joined(*base.grip, m_now.at), .width = m_now.width_m, .height = m_now.height_m};
		at_them = !m_takes && !squeezes ? Meets(mover, now) || Touches(mover, now) : false;
		if (begins && !m_takes && (Meets(mover, now) || Touches(mover, now))) {
			m_takes = m_moves = true;
			m_from            = Joined(Inverse(*mover.grip), now.centre);
		}
		if (m_moves && (controllers.held & stick) != 0) {
			Own().reset();
			m_moves = false;
		} else if (m_moves) {
			Pose near = Along(Joined(Inverse(*base.grip), Joined(*mover.grip, m_from)), m_now.hand, -m_now.width_m / 2);
			if (const float far = std::hypot(near.position[0], near.position[1], near.position[2]); far > FigurePlaces::REACH_M) {
				for (float& v: near.position) {
					v *= FigurePlaces::REACH_M / far;
				}
			}
			if (IsRight(near)) {
				Own() = m_now.hand == LEFT ? near : Mirrored(near);
			}
		}
	}
	if (m_takes || at_them) { // (a grip that is on its way to them is not to do something else first)
		mover.squeeze = mover.second = 0;
		controllers.held &= ~shoulder;
	}
	if (m_takes) {
		mover.trigger = 0;
		controllers.held &= ~stick;
	}
	return was && !m_moves;
}

const OverlayPlace::Now& OverlayPlace::Step(const OverlayArea& area, bool open, const ControllersNow& controllers, const std::optional<Look>& look) {
	if (area.at != m_at) {
		m_at    = area.at;
		m_looks = m_off = m_moves = false;
	}
	m_now  = {};
	m_open = false;
	if (m_at == OverlayAt::InView || m_at >= OverlayAt::Count) {
		return m_now;
	}
	const size_t hand = m_at == OverlayAt::LeftHand || m_at == OverlayAt::LeftSleeve ? LEFT : RIGHT;
	const Hold&  hold = m_at == OverlayAt::LeftHand || m_at == OverlayAt::RightHand ? HANDLE : WRIST;
	const auto&  held = controllers.hands[hand];
	m_off             = controllers.asked ? !held.there : m_off; // (the headset's own menu has them, and nobody can say)
	if (m_off) {
		return m_now;
	}
	m_open                = open;
	const float wide      = area.width_mm != 0 ? static_cast<float>(area.width_mm) / 1000 : WIDTH_M;
	const Pose  near      = Near(hand);
	m_now                 = {.is = Is::Hidden, .hand = hand, .at = Along(near, hand, wide / 2), .width_m = wide, .height_m = wide * static_cast<float>(area.height) / static_cast<float>(area.width)};
	// Who can move them has to see them, and not only as on a watch.
	m_looks = held.grip && (!hold.watch || (look && LooksAt(*look, Joined(*held.grip, Along(near, hand, WATCH_M)), m_looks)));
	if (!m_looks && !(open && held.grip)) {
		return m_now;
	}
	m_now.is        = Is::AtHand;
	m_now.from_seat = Joined(*held.grip, m_now.at);
	if (const auto& mover = controllers.hands[1 - hand]; open && mover.there && mover.grip) {
		if (const auto meets = Meets(mover, {m_now.from_seat, m_now.width_m, m_now.height_m})) {
			m_now.ray = Ray {AimOf(mover).position, *meets, 1 - hand, true, m_moves};
		}
	}
	return m_now;
}

} // namespace KytyLink
