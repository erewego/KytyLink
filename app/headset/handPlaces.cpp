#include "app/headset/handPlaces.h"

#include "app/headset/runtime.h"

namespace KytyLink {

namespace {

constexpr auto NUMBER = XR_ACTION_TYPE_FLOAT_INPUT;
constexpr auto BUTTON = XR_ACTION_TYPE_BOOLEAN_INPUT;
constexpr auto POSE   = XR_ACTION_TYPE_POSE_INPUT;

using Two = std::array<const char*, 2>;

constexpr Two Both(const char* place) {
	return {place, place};
}
constexpr Two Left(const char* place) {
	return {place, nullptr};
}
constexpr Two Right(const char* place) {
	return {nullptr, place};
}

constexpr HandAction Plain(HandAct act, const char* name, XrActionType type, HandNeed need = HandNeed::Always) {
	return {act, name, type, NO_BUTTON, 0, need};
}
constexpr HandAction Press(HandAct act, const char* name, PadButton button) {
	return {act, name, BUTTON, button, 0, HandNeed::Always};
}
constexpr HandAction Touch(HandAct act, const char* name, HandPart part) {
	return {act, name, BUTTON, NO_BUTTON, part, HandNeed::Finer};
}

constexpr std::array<HandAction, HAND_ACTS> ACTIONS = {{
    Plain(HandAct::Trigger, "trigger", NUMBER),
    Plain(HandAct::Squeeze, "squeeze", NUMBER),
    Plain(HandAct::SecondStage, "squeeze_second", NUMBER, HandNeed::Finer), // (a number, for there are grips that tell how hard)
    Plain(HandAct::Stick, "stick", XR_ACTION_TYPE_VECTOR2F_INPUT),
    Plain(HandAct::Grip, "grip", POSE),
    Plain(HandAct::Aim, "aim", POSE, HandNeed::Aim),
    Plain(HandAct::Shake, "shake", XR_ACTION_TYPE_VIBRATION_OUTPUT),
    Press(HandAct::SqueezePress, "squeeze_press", PadButton::LeftShoulder),
    Press(HandAct::Bumper, "bumper", PadButton::LeftShoulder),
    Press(HandAct::StickClick, "stick_click", PadButton::LeftStick),
    Press(HandAct::A, "a", PadButton::South),
    Press(HandAct::B, "b", PadButton::East),
    Press(HandAct::X, "x", PadButton::West),
    Press(HandAct::Y, "y", PadButton::North),
    Press(HandAct::Up, "up", PadButton::Up),
    Press(HandAct::Down, "down", PadButton::Down),
    Press(HandAct::Left, "left", PadButton::Left),
    Press(HandAct::Right, "right", PadButton::Right),
    Press(HandAct::Menu, "menu", PadButton::Start),
    Press(HandAct::View, "view", PadButton::Back),
    Touch(HandAct::TriggerTouch, "trigger_touch", PART_TRIGGER),
    Touch(HandAct::SqueezeTouch, "squeeze_touch", PART_GRIP),
    Touch(HandAct::BumperTouch, "bumper_touch", PART_BUMPER),
    Touch(HandAct::StickTouch, "stick_touch", PART_STICK),
    Touch(HandAct::ATouch, "a_touch", PART_A),
    Touch(HandAct::BTouch, "b_touch", PART_B),
    Touch(HandAct::XTouch, "x_touch", PART_X),
    Touch(HandAct::YTouch, "y_touch", PART_Y),
    Touch(HandAct::UpTouch, "up_touch", PART_UP),
    Touch(HandAct::DownTouch, "down_touch", PART_DOWN),
    Touch(HandAct::LeftTouch, "left_touch", PART_LEFT),
    Touch(HandAct::RightTouch, "right_touch", PART_RIGHT),
    Touch(HandAct::MenuTouch, "menu_touch", PART_MENU),
    Touch(HandAct::ViewTouch, "view_touch", PART_VIEW),
    Touch(HandAct::ThumbRestTouch, "thumb_rest_touch", PART_THUMB_REST),
}};

constexpr bool InOrder() {
	for (size_t i = 0; i < ACTIONS.size(); i++) {
		if (static_cast<size_t>(ACTIONS[i].act) != i) {
			return false;
		}
	}
	return true;
}
static_assert(InOrder());

// The Steam Frame's: a pad in two halves, with the cross on the left. Each part of it feels a finger. Its grips click once more beyond the pull.
constexpr HandPlace FRAME[] = {
    {HandAct::Trigger, Both("input/trigger/value")},
    {HandAct::Squeeze, Both("input/squeeze/value")},
    {HandAct::SecondStage, Both("input/squeeze/click")},
    {HandAct::Stick, Both("input/thumbstick")},
    {HandAct::Grip, Both("input/grip/pose")},
    {HandAct::Aim, Both("input/aim/pose")},
    {HandAct::Shake, Both("output/haptic")},
    {HandAct::Bumper, Both("input/bumper/click")},
    {HandAct::StickClick, Both("input/thumbstick/click")},
    {HandAct::A, Right("input/a/click")},
    {HandAct::B, Right("input/b/click")},
    {HandAct::X, Right("input/x/click")},
    {HandAct::Y, Right("input/y/click")},
    {HandAct::Up, Left("input/dpad_up/click")},
    {HandAct::Down, Left("input/dpad_down/click")},
    {HandAct::Left, Left("input/dpad_left/click")},
    {HandAct::Right, Left("input/dpad_right/click")},
    {HandAct::Menu, Right("input/menu/click")},
    {HandAct::View, Left("input/view/click")},
    {HandAct::TriggerTouch, Both("input/trigger/touch")},
    {HandAct::SqueezeTouch, Both("input/squeeze/touch")},
    {HandAct::BumperTouch, Both("input/bumper/touch")},
    {HandAct::StickTouch, Both("input/thumbstick/touch")},
    {HandAct::ATouch, Right("input/a/touch")},
    {HandAct::BTouch, Right("input/b/touch")},
    {HandAct::XTouch, Right("input/x/touch")},
    {HandAct::YTouch, Right("input/y/touch")},
    {HandAct::UpTouch, Left("input/dpad_up/touch")},
    {HandAct::DownTouch, Left("input/dpad_down/touch")},
    {HandAct::LeftTouch, Left("input/dpad_left/touch")},
    {HandAct::RightTouch, Left("input/dpad_right/touch")},
    {HandAct::MenuTouch, Right("input/menu/touch")},
    {HandAct::ViewTouch, Left("input/view/touch")},
};

// Touch's grips are shoulders: it has no others, and most titles use those more.
constexpr HandPlace TOUCH[] = {
    {HandAct::Trigger, Both("input/trigger/value")},
    {HandAct::Squeeze, Both("input/squeeze/value")},
    {HandAct::Stick, Both("input/thumbstick")},
    {HandAct::Grip, Both("input/grip/pose")},
    {HandAct::Aim, Both("input/aim/pose")},
    {HandAct::Shake, Both("output/haptic")},
    {HandAct::SqueezePress, Both("input/squeeze/value")},
    {HandAct::StickClick, Both("input/thumbstick/click")},
    {HandAct::A, Right("input/a/click")},
    {HandAct::B, Right("input/b/click")},
    {HandAct::X, Left("input/x/click")},
    {HandAct::Y, Left("input/y/click")},
    {HandAct::Menu, Left("input/menu/click")},
    {HandAct::TriggerTouch, Both("input/trigger/touch")},
    {HandAct::StickTouch, Both("input/thumbstick/touch")},
    {HandAct::ATouch, Right("input/a/touch")},
    {HandAct::BTouch, Right("input/b/touch")},
    {HandAct::XTouch, Left("input/x/touch")},
    {HandAct::YTouch, Left("input/y/touch")},
    {HandAct::ThumbRestTouch, Both("input/thumbrest/touch")},
};

constexpr HandPlace SIMPLE[] = {
    {HandAct::Trigger, Both("input/select/click")},
    {HandAct::Grip, Both("input/grip/pose")},
    {HandAct::Aim, Both("input/aim/pose")},
    {HandAct::Shake, Both("output/haptic")},
    {HandAct::Menu, Both("input/menu/click")},
};

} // namespace

const std::array<HandAction, HAND_ACTS> HAND_ACTIONS = ACTIONS;

const std::array<HandProfile, 4> HAND_PROFILES = {{
    {"/interaction_profiles/valve/frame_controller_valve", FRAME_CONTROLLERS, FRAME},
    {"/interaction_profiles/oculus/touch_controller", nullptr, TOUCH},
    {"/interaction_profiles/meta/touch_controller_plus", XR_META_TOUCH_CONTROLLER_PLUS_EXTENSION_NAME, TOUCH},
    {"/interaction_profiles/khr/simple_controller", nullptr, SIMPLE},
}};

} // namespace KytyLink
