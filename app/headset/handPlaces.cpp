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
    Plain(HandAct::Closed, "closed", NUMBER, HandNeed::Finer),
    Plain(HandAct::Stick, "stick", XR_ACTION_TYPE_VECTOR2F_INPUT),
    Plain(HandAct::Trackpad, "trackpad", XR_ACTION_TYPE_VECTOR2F_INPUT),
    Plain(HandAct::TrackpadPress, "trackpad_press", NUMBER), // (a runtime makes 0 and 1 of a click: the specification has it so)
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
    Touch(HandAct::TrackpadTouch, "trackpad_touch", PART_TRACKPAD),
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

// HTC Vive's: a trackpad in place of a stick and of four buttons (WAND_PAD), and grips that only click.
constexpr HandPlace WAND[] = {
    {HandAct::Trigger, Both("input/trigger/value")},
    {HandAct::Trackpad, Both("input/trackpad")},
    {HandAct::TrackpadPress, Both("input/trackpad/click")},
    {HandAct::Grip, Both("input/grip/pose")},
    {HandAct::Aim, Both("input/aim/pose")},
    {HandAct::Shake, Both("output/haptic")},
    {HandAct::SqueezePress, Both("input/squeeze/click")},
    {HandAct::Menu, Both("input/menu/click")},
    {HandAct::TrackpadTouch, Both("input/trackpad/touch")},
};

// Valve Index: A and B on either hand, and no menu button for an app: INDEX_PAD is that. The value of its grip is full as soon as the hand is closed around it, which it is
// all the time; so a pull is what presses it, and the value only tells whether the fingers are there.
constexpr HandPlace INDEX[] = {
    {HandAct::Trigger, Both("input/trigger/value")},
    {HandAct::Squeeze, Both("input/squeeze/force")},
    {HandAct::Closed, Both("input/squeeze/value")},
    {HandAct::Stick, Both("input/thumbstick")},
    {HandAct::Trackpad, Both("input/trackpad")},
    {HandAct::TrackpadPress, Both("input/trackpad/force")},
    {HandAct::Grip, Both("input/grip/pose")},
    {HandAct::Aim, Both("input/aim/pose")},
    {HandAct::Shake, Both("output/haptic")},
    {HandAct::StickClick, Both("input/thumbstick/click")},
    {HandAct::A, Right("input/a/click")},
    {HandAct::B, Right("input/b/click")},
    {HandAct::X, Left("input/a/click")},
    {HandAct::Y, Left("input/b/click")},
    {HandAct::TriggerTouch, Both("input/trigger/touch")},
    {HandAct::StickTouch, Both("input/thumbstick/touch")},
    {HandAct::ATouch, Right("input/a/touch")},
    {HandAct::BTouch, Right("input/b/touch")},
    {HandAct::XTouch, Left("input/a/touch")},
    {HandAct::YTouch, Left("input/b/touch")},
    {HandAct::TrackpadTouch, Both("input/trackpad/touch")},
};

// Windows Mixed Reality: a stick, and a trackpad in place of the four buttons (MIXED_PAD). It feels a finger there and nowhere else.
constexpr HandPlace MIXED[] = {
    {HandAct::Trigger, Both("input/trigger/value")},
    {HandAct::Stick, Both("input/thumbstick")},
    {HandAct::Trackpad, Both("input/trackpad")},
    {HandAct::TrackpadPress, Both("input/trackpad/click")},
    {HandAct::Grip, Both("input/grip/pose")},
    {HandAct::Aim, Both("input/aim/pose")},
    {HandAct::Shake, Both("output/haptic")},
    {HandAct::SqueezePress, Both("input/squeeze/click")},
    {HandAct::StickClick, Both("input/thumbstick/click")},
    {HandAct::Menu, Both("input/menu/click")},
    {HandAct::TrackpadTouch, Both("input/trackpad/touch")},
};

// The later ones of HP: as Touch, and they feel no finger.
constexpr HandPlace MIXED_HP[] = {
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
    {HandAct::Menu, Both("input/menu/click")},
};

// Pico's, on the headset itself: as Touch, without the place for the thumb to rest. The Neo 3 has a menu button on either hand.
constexpr HandPlace PICO_NEO3[] = {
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
    {HandAct::Menu, Both("input/menu/click")},
    {HandAct::TriggerTouch, Both("input/trigger/touch")},
    {HandAct::StickTouch, Both("input/thumbstick/touch")},
    {HandAct::ATouch, Right("input/a/touch")},
    {HandAct::BTouch, Right("input/b/touch")},
    {HandAct::XTouch, Left("input/x/touch")},
    {HandAct::YTouch, Left("input/y/touch")},
};
constexpr HandPlace PICO4[] = {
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

const std::array<HandProfile, 11> HAND_PROFILES = {{
    {"/interaction_profiles/valve/frame_controller_valve", FRAME_CONTROLLERS, FRAME},
    {"/interaction_profiles/oculus/touch_controller", nullptr, TOUCH},
    {"/interaction_profiles/meta/touch_controller_plus", XR_META_TOUCH_CONTROLLER_PLUS_EXTENSION_NAME, TOUCH},
    {"/interaction_profiles/htc/vive_controller", nullptr, WAND},
    {"/interaction_profiles/valve/index_controller", nullptr, INDEX},
    {"/interaction_profiles/microsoft/motion_controller", nullptr, MIXED},
    {"/interaction_profiles/hp/mixed_reality_controller", XR_EXT_HP_MIXED_REALITY_CONTROLLER_EXTENSION_NAME, MIXED_HP},
    {"/interaction_profiles/bytedance/pico_neo3_controller", XR_BD_CONTROLLER_INTERACTION_EXTENSION_NAME, PICO_NEO3},
    {"/interaction_profiles/bytedance/pico4_controller", XR_BD_CONTROLLER_INTERACTION_EXTENSION_NAME, PICO4},
    {"/interaction_profiles/bytedance/pico_ultra_controller_bd", XR_BD_ULTRA_CONTROLLER_INTERACTION_EXTENSION_NAME, PICO4},
    {"/interaction_profiles/khr/simple_controller", nullptr, SIMPLE},
}};

namespace {

// A stick that is pressed, and Cross and Circle or Square and Triangle: three things for one thumb on one pad, beside the stick itself. The pressed stick has the middle, for sprinting
// and the emulator's menu need it during a full push; half the way out is where other programs' files for these controllers end the middle, too. The quarters to the sides belong to
// it, so that nobody who walks sideways or turns presses a face button. Lower and upper are the face buttons as they lie on any pad.
constexpr TrackpadRule WAND_PAD = {.stick     = true,
                                   .middle    = 0.5f,
                                   .steep     = 1,
                                   .middle_is = {PadButton::LeftStick, PadButton::RightStick},
                                   .lower_is  = {PadButton::West, PadButton::South},
                                   .upper_is  = {PadButton::North, PadButton::East}};
// Below and above are the same buttons as in SteamVR's own file for these controllers. That has nothing at the sides; here they are halves, so that no press goes amiss: with a stick
// beside it, nothing else has to fit on it.
constexpr TrackpadRule MIXED_PAD = {.lower_is = {PadButton::West, PadButton::South}, .upper_is = {PadButton::North, PadButton::East}};
// The menu button, on either hand: with one stick or the other pressed it is something else, and one thumb cannot do both.
constexpr TrackpadRule INDEX_PAD = {.middle = 9, .middle_is = {PadButton::Start, PadButton::Start}};

// SteamVR passes a wish for no frequency on as 0. By what others report an Index then does not shake at all, and a Sense clicks once. Not tried here.
constexpr float SHAKE_HZ = 170;

constexpr char BY_STEAMVR[] = " by SteamVR";

// The first that fits.
constexpr HandKind KINDS[] = {
    {.profile = "/interaction_profiles/htc/vive_controller", .called = "Vive wands", .trackpad = &WAND_PAD},
    {.profile = "/interaction_profiles/valve/index_controller", .called = "Index controllers", .trackpad = &INDEX_PAD, .presses_grip = true, .shake_hz = SHAKE_HZ},
    {.profile = "/interaction_profiles/microsoft/motion_controller", .called = "Windows Mixed Reality controllers", .trackpad = &MIXED_PAD},
    {.profile = "/interaction_profiles/hp/mixed_reality_controller", .called = "HP Reverb G2 controllers"},
    {.profile = "/interaction_profiles/bytedance/pico_neo3_controller", .called = "Pico Neo 3 controllers"},
    {.profile = "/interaction_profiles/bytedance/pico4_controller", .called = "Pico 4 controllers"},
    {.profile = "/interaction_profiles/bytedance/pico_ultra_controller_bd", .called = "Pico 4 Ultra controllers"},
    // OpenXR has no profile for these. SteamVR hands them out as Touch, by its file for them, and names the headset so.
    {.profile = "/interaction_profiles/oculus/touch_controller", .headset = "playstation_vr2", .called = "PS VR2 Sense controllers, which come as Touch", .shake_hz = SHAKE_HZ, .shapes = true, .no_menu = true},
    // Its files for Touch have no place for the menu button, neither for a Quest's own nor for a Pico's, which come so as well.
    {.profile = "/interaction_profiles/oculus/touch_controller", .headset = BY_STEAMVR, .no_menu = true},
    {.profile = "/interaction_profiles/meta/touch_controller_plus", .headset = BY_STEAMVR, .no_menu = true},
    {.profile = nullptr},
};

} // namespace

const HandKind& KindOf(std::string_view profile, std::string_view headset) {
	const HandKind* kind = KINDS;
	while (kind->profile != nullptr && (profile != kind->profile || (kind->headset != nullptr && headset.find(kind->headset) == std::string_view::npos))) {
		kind++;
	}
	return *kind;
}

} // namespace KytyLink
