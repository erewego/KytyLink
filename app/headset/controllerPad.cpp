#include "app/headset/controllerPad.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace KytyLink {

namespace {
PadLook LookOf(const ControllersNow& now) {
	return now.Has(PadButton::Up) ? PadLook::Steam : now.shapes ? PadLook::PlayStation : PadLook::Xbox;
}


constexpr float    PULLED     = 0.6f; // a trigger, as a press for the pages
constexpr float    LET_GO     = 0.4f;
constexpr uint16_t GRIP_FREE  = 13107; // under this it is let go: LET_GO. A hand that holds the controller rests on its grip, and never lets it go all the way
constexpr float    PAST_M     = 1.0f; // a ray that hits nothing

constexpr uint32_t Bit(PadButton b) {
	return 1u << static_cast<uint32_t>(b);
}

constexpr uint32_t STICKS = Bit(PadButton::LeftStick) | Bit(PadButton::RightStick);
constexpr uint32_t GRIPS  = Bit(PadButton::LeftShoulder) | Bit(PadButton::RightShoulder);
constexpr uint32_t FACES = Bit(PadButton::South) | Bit(PadButton::East) | Bit(PadButton::West) | Bit(PadButton::North);

// Two single bits of it, each in the other's place.
constexpr uint32_t Exchanged(uint32_t bits, uint32_t a, uint32_t b) {
	return (bits & ~(a | b)) | ((bits & a) != 0 ? b : 0) | ((bits & b) != 0 ? a : 0);
}

int16_t Stick(float x) {
	return static_cast<int16_t>(std::lround(std::clamp(x, -1.0f, 1.0f) * 32767));
}

uint16_t Trigger(float x) {
	return static_cast<uint16_t>(std::lround(std::clamp(x, 0.0f, 1.0f) * 32767));
}

} // namespace

// Which button the one that opens a menu is, for as long as it is held.
uint32_t ControllerPad::MenuButton(const ControllersNow& now) {
	if ((now.held & Bit(PadButton::Start)) == 0) {
		return m_menu_is = 0;
	}
	if (m_menu_is == 0) {
		const auto held = [&](PadButton a, PadButton b) { return (now.held & (Bit(a) | Bit(b))) == (Bit(a) | Bit(b)); };
		m_menu_is       = Bit(PadButton::Start);
		if (!now.Has(PadButton::Back) && (held(PadButton::LeftShoulder, PadButton::RightShoulder) || held(PadButton::RightStick, PadButton::RightStick))) {
			m_menu_is = Bit(PadButton::Back); // (with the shoulders it is the chord for the panel)
		}
	}
	return m_menu_is;
}

// `held` with what both sticks are in it, in place of them.
uint32_t ControllerPad::BothSticks(uint32_t held, bool stand_in, uint64_t now_us) {
	const uint32_t sticks = held & STICKS;
	if (sticks == 0) {
		m_stick_at = 0;
		m_both     = false;
		return held;
	}
	const uint32_t before = m_held & STICKS;
	m_stick_at            = m_stick_at != 0 ? m_stick_at : now_us;
	if (!m_both && stand_in && sticks == STICKS && before != STICKS && now_us - m_stick_at <= AT_ONCE_US) {
		const uint32_t grips = held & GRIPS;
		m_both               = true;
		m_both_are           = grips == 0 ? Bit(PadButton::Start) : grips == Bit(PadButton::LeftShoulder) ? Bit(PadButton::Start) | Bit(PadButton::LeftStick) : Bit(PadButton::Back); // (with both it is the chord for the panel)
	}
	return m_both ? (held & ~STICKS) | (sticks == STICKS ? m_both_are : 0) : held;
}

// What is held and touched, by its meaning: with the four buttons swapped, if that is wanted.
ControllersNow ControllerPad::Meant(const ControllersNow& now) {
	ControllersNow is = now;
	if ((now.held & FACES) == 0) { // else the press that has changed the setting would become another one
		m_swaps = m_swap;
	}
	if (m_swaps) {
		is.held = Exchanged(Exchanged(now.held, Bit(PadButton::South), Bit(PadButton::East)), Bit(PadButton::West), Bit(PadButton::North));
		for (auto& hand: is.hands) {
			hand.felt = Exchanged(Exchanged(hand.felt, PART_A, PART_B), PART_X, PART_Y);
		}
	}
	return is;
}

void ControllerPad::Take(const ControllersNow& seen, bool focused, const Plane& pages, uint64_t now_us, std::vector<PageEvent>& events) {
	const ControllersNow now = Meant(seen);
	const bool there = now.hands[LEFT].there || now.hands[RIGHT].there;
	m_seen_at        = there || (!focused && m_there) ? now_us : m_seen_at;
	m_there          = there || (m_there && now_us - m_seen_at < GONE_US);
	if (!now.profile.empty() && now.profile != m_profile) {
		m_profile = now.profile;
		m_parts   = {};
	}

	m_to_panel          = now.Has(PadButton::Back) ? PanelWay {PanelWay::By::Shoulders, LookOf(now)} : PanelWay {now.no_menu ? PanelWay::By::Sticks : PanelWay::By::Grips};
	const uint32_t held = BothSticks((now.held & ~Bit(PadButton::Start)) | MenuButton(now), now.no_menu, now_us);
	Press(held, now, events);
	for (size_t i = 0; i < PAD_BUTTONS; i++) {
		if (((held ^ m_held) >> i & 1u) != 0) {
			m_title.Button(static_cast<PadButton>(i), (held >> i & 1u) != 0);
		}
	}
	if (((held ^ m_held) & Bit(PadButton::Start)) != 0) {
		m_options = (held & Bit(PadButton::Start)) != 0 ? now_us : 0;
	}
	m_held               = held;
	const auto& left     = now.hands[LEFT];
	const auto& right    = now.hands[RIGHT];
	m_title.Sticks({Stick(left.stick_x), Stick(-left.stick_y), Stick(right.stick_x), Stick(-right.stick_y)});
	m_title.Triggers({Trigger(left.trigger), Trigger(right.trigger)});
	for (size_t i = 0; i < m_grips.size(); i++) {
		const auto& hand = now.hands[i];
		m_grips[i]       = Trigger(hand.squeeze);
		m_seconds[i]     = Trigger(hand.second);
		m_grip_waits[i]  = m_grip_waits[i] && (m_grips[i] >= GRIP_FREE || m_seconds[i] >= GRIP_FREE);
		m_felt[i]        = hand.felt;
		if (hand.there) {
			m_parts[i] = {hand.has, hand.feels, hand.grip_is};
		}
	}
	Turn(now, now_us);
	Point(now, pages, events);
}

// While it lies still it says so once, and then nothing, which would be a datagram each refresh. When it turns again it lies still once more at first: what comes next counts for the time since, and that was no turning.
// (It is said, and not left out: a host may go on with the last that it heard.)
void ControllerPad::Turn(const ControllersNow& now, uint64_t now_us) {
	m_hand_motion.Take(now, now_us);
	const bool rests = !m_to_title || !m_gyro;
	if (!rests || !m_rested) {
		m_motion = m_hand_motion.Of(m_gyro.value_or(RIGHT), rests || m_rested);
	}
	m_rested = rests;
}

// The hand that points, and the ray that shows it.
void ControllerPad::Point(const ControllersNow& now, const Plane& pages, std::vector<PageEvent>& events) {
	std::array<Hand, 2> hands;
	for (size_t i = 0; i < hands.size(); i++) {
		const auto& hand = now.hands[i];
		m_pulled[i]      = hand.trigger > (m_pulled[i] ? LET_GO : PULLED);
		const auto& aim  = hand.aim ? hand.aim : hand.grip; // (a runtime that does not tell where it points)
		hands[i]         = {.there = hand.there && aim.has_value(), .aim = aim.value_or(Pose {}), .trigger = m_pulled[i], .stick = hand.stick_y};
	}
	hands[RIGHT].back = (now.held & Bit(PadButton::East)) != 0;
	hands[LEFT].back  = (now.held & Bit(PadButton::North)) != 0 && !now.Has(PadButton::Up); // (with a cross on the left Y is on the right)
	m_pointer.Take(hands, pages, events);
	m_ray.reset();
	const Hand& hand = hands[m_pointer.Pointing()];
	if (!hand.there) {
		return;
	}
	float      x    = 0;
	float      y    = 0;
	const auto from = hand.aim.position;
	Vector3    to   = Joined(hand.aim, {{0, 0, 0, 1}, {0, 0, -PAST_M}}).position;
	const bool meets = RayOnPlane(hand.aim, pages, x, y) && x >= 0 && x < 1 && y >= 0 && y < 1;
	if (meets) {
		to = Joined(pages.centre, {{0, 0, 0, 1}, {(x - 0.5f) * pages.width, (0.5f - y) * pages.height, 0}}).position;
	}
	m_ray = Ray {from, to, m_pointer.Pointing(), meets, hand.trigger};
}

// What does the same for the pages as on a pad.
void ControllerPad::Press(uint32_t held, const ControllersNow& now, std::vector<PageEvent>& events) const {
	const uint32_t changed = held ^ m_held;
	const auto     event   = [&](PageEvent::Kind kind, PadButton b) -> PageEvent& {
		auto& e = events.emplace_back();
		e.kind  = kind;
		e.by    = By::Pad;
		e.pad   = LookOf(now);
		e.down  = (held & Bit(b)) != 0;
		return e;
	};
	for (const auto& [button, direction]: {std::pair {PadButton::Left, Direction::Left}, std::pair {PadButton::Right, Direction::Right},
	                                       std::pair {PadButton::Up, Direction::Up}, std::pair {PadButton::Down, Direction::Down}}) {
		if ((changed & Bit(button)) != 0) {
			event(PageEvent::Kind::Move, button).direction = direction;
		}
	}
	for (const PadButton button: {PadButton::South, PadButton::West}) { // the lower one of either hand
		if ((changed & held & Bit(button)) != 0 && (button == PadButton::South || !now.Has(PadButton::Up))) {
			event(PageEvent::Kind::Press, button);
		}
	}
	for (const PadButton button: {PadButton::LeftShoulder, PadButton::RightShoulder}) {
		if ((changed & held & Bit(button)) != 0) {
			event(PageEvent::Kind::Tab, button).down = button == PadButton::RightShoulder;
		}
	}
}

bool ControllerPad::TakeHeld(uint64_t now_us) {
	if (m_options == 0 || now_us < m_options + OPTIONS_HOLD_US) {
		return false;
	}
	m_options = 0;
	return true;
}

void ControllerPad::ToTitle(bool to_title) {
	if (to_title != m_to_title) {
		m_to_title   = to_title;
		m_grip_waits = {true, true};
		m_title.ToTitle(to_title);
	}
}

void ControllerPad::Serve(PadsLink& link) {
	if (const uint32_t connection = link.Connection(); connection != m_connection) {
		m_connection = connection;
		m_told.reset();
		m_sent.reset();
		m_title.Restart();
		m_grip_waits = {true, true};
	}
	if (m_connection == 0) {
		return;
	}
	if (!m_there) {
		if (std::exchange(m_told, std::nullopt)) {
			link.Gone(m_number);
			m_sent.reset();
			m_title.Restart();
		}
		return;
	}
	PadDescription is {.pad = m_number, .can = PAD_GYRO | PAD_HAPTICS | PAD_MOTORS, .way = PadWay::Direct};
	std::snprintf(is.name.data(), is.name.size(), "Headset controllers");
	std::snprintf(is.profile.data(), is.profile.size(), "%s", m_profile.c_str());
	for (size_t i = 0; i < m_parts.size(); i++) {
		is.hand_buttons[i] = m_parts[i].buttons;
		is.hand_feels[i]   = m_parts[i].feels;
		is.hand_grips[i]   = m_parts[i].grip;
	}
	if (m_told != is) {
		link.Describe(is);
		m_told = is;
	}
	PadState state = m_title.State();
	state.motion   = m_motion;
	for (size_t i = 0; i < m_grips.size(); i++) {
		const bool given       = m_to_title && !m_grip_waits[i];
		state.grips[i]         = given ? m_grips[i] : uint16_t {0};
		state.second_stages[i] = given ? m_seconds[i] : uint16_t {0};
		state.felt[i]          = m_to_title ? m_felt[i] : 0; // a finger that rests there is there: it does not have to be put down anew
	}
	if (m_sent != state) {
		link.State(m_number, state);
		m_sent = state;
	}
}

} // namespace KytyLink
