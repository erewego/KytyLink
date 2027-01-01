#include "app/headset/overlayPlace.h"

#include <cmath>
#include <numbers>
#include <utility>

namespace KytyLink {

namespace {

// By the grip's own directions (OpenXR's grip pose): z goes out at the lower end of what is held, y from the fingers to the wrist, and x to the side, out of the left palm and into the right one.
struct Hold {
	// At the left hand, as its grip sees it: the point of the figures that stays where it is, however large they are, and how they are turned.
	Pose  near;
	float way;  // from there they reach to the right (1) or to the left (-1),
	float down; // and this part of their height hangs below it
	// In degrees: how much their front, or the back of the wrist, may be turned away from the eyes, and how far from where the head points it may be. Nobody knows here where the eyes look. Once they
	// are seen it is a little more, so that they do not flicker at the edge.
	float faces_within, faces_until, looks_within, looks_until;
};
// Below the handle, whose lower end is 5.4 cm behind the middle of the hand: their upper edge is level with it, they reach to the side of the other hand, and lean back by 29 degrees from upright to
// the handle. Their front is turned to the player nearly all the time in play, 20 degrees away in the middle, so that what counts is where the head points: both together came by chance for 1 % of nine
// minutes at the right hand and never at the left one.
constexpr Hold HANDLE = {.near = {{-0.8616f, 0, 0, 0.5075f}, {0.049f, 0.056f, 0.054f}}, .way = 1, .down = 1, .faces_within = 45, .faces_until = 55, .looks_within = 40, .looks_until = 48};
// Along the forearm, with the lines towards the hand. What tells a look at the wrist from play is how the hand is turned: who looks at a watch turns the eyes down and hardly the head. Less than 0.2 %.
constexpr Hold WRIST  = {.near = {{0.6204f, -0.2874f, -0.5945f, 0.4232f}, {-0.012f, 0.057f, 0.055f}}, .way = -1, .down = 0.5f, .faces_within = 55, .faces_until = 65, .looks_within = 50, .looks_until = 60};
constexpr float WIDTH_M    = 0.20f; // when the host does not say
constexpr float WATCH_M    = 0.04f; // from their end at the wrist: what the player has to look at

constexpr float PULLED = 0.6f, LET_GO = 0.4f; // the grip that moves them
constexpr float BESIDE_M = 0.015f; // a ray may miss them by so much: the bar is hardly higher than a finger
constexpr float TOUCH_M  = 0.07f;

float Radians(float degrees) {
	return degrees * std::numbers::pi_v<float> / 180;
}

float Dot(const Vector3& a, const Vector3& b) {
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// The same at the other hand, with lines that still read from left to right.
Pose Mirrored(const Pose& p) {
	return {{p.orientation[0], -p.orientation[1], -p.orientation[2], p.orientation[3]}, {-p.position[0], p.position[1], p.position[2]}};
}

// From the point that stays to their middle, as they see it.
Vector3 ToMiddle(const Hold& hold, size_t hand, float width, float height) {
	return {(hand == LEFT ? hold.way : -hold.way) * width / 2, (0.5f - hold.down) * height, 0};
}

Pose Moved(const Pose& p, const Vector3& by) {
	return Joined(p, {{0, 0, 0, 1}, by});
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

bool LooksAt(const OverlayPlace::Look& look, const Hold& hold, const Pose& at, bool already) {
	Vector3     to     = {at.position[0] - look.from[0], at.position[1] - look.from[1], at.position[2] - look.from[2]};
	const float length = std::sqrt(Dot(to, to));
	if (length <= 0) {
		return false;
	}
	for (float& v: to) {
		v /= length;
	}
	return Dot(look.along, to) >= std::cos(Radians(already ? hold.looks_until : hold.looks_within)) &&
	       -Dot(Turned(at.orientation, {0, 0, 1}), to) >= std::cos(Radians(already ? hold.faces_until : hold.faces_within));
}

bool AtHandle(OverlayAt at) {
	return at == OverlayAt::LeftHand || at == OverlayAt::RightHand;
}

const Hold& HoldFor(OverlayAt at) {
	return AtHandle(at) ? HANDLE : WRIST;
}

} // namespace

Pose OverlayPlace::Near(size_t hand) const {
	const auto& own  = AtHandle(m_at) ? m_places.hand : m_places.sleeve;
	const Pose  near = own ? *own : HoldFor(m_at).near;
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
			const auto to   = ToMiddle(HoldFor(m_at), m_now.hand, m_now.width_m, m_now.height_m);
			Pose       near = Moved(Joined(Inverse(*base.grip), Joined(*mover.grip, m_from)), {-to[0], -to[1], 0});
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
	const Hold&  hold = HoldFor(m_at);
	const auto&  held = controllers.hands[hand];
	m_off             = controllers.asked ? !held.there : m_off; // (the headset's own menu has them, and nobody can say)
	if (m_off) {
		return m_now;
	}
	m_open                = open;
	const float wide      = area.width_mm != 0 ? static_cast<float>(area.width_mm) / 1000 : WIDTH_M;
	const float high      = wide * static_cast<float>(area.height) / static_cast<float>(area.width);
	const Pose  near      = Near(hand);
	const auto  middle    = ToMiddle(hold, hand, wide, high);
	m_now                 = {.is = Is::Hidden, .hand = hand, .at = Moved(near, middle), .width_m = wide, .height_m = high};
	// Who can move them has to see them, also without looking there.
	const Pose  looked_at = AtHandle(m_at) ? m_now.at : Moved(near, {std::copysign(WATCH_M, middle[0]), 0, 0});
	m_looks               = held.grip && look && LooksAt(*look, hold, Joined(*held.grip, looked_at), m_looks);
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
