#ifndef KYTYLINK_APP_HEADSET_HANDPLACES_H_
#define KYTYLINK_APP_HEADSET_HANDPLACES_H_

#include "app/headset/trackpad.h"
#include "protocol/pads.h"

#ifndef XR_NO_PROTOTYPES
#define XR_NO_PROTOTYPES
#endif
#include <openxr/openxr.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace KytyLink {

// What is asked of a headset's controllers, by its meaning. On which place of which kind of controller that is, is data: handPlaces.cpp has a list for each
// kind, and nothing else in the app knows them apart.
enum class HandAct : uint8_t {
	Trigger, Squeeze, SecondStage,
	Closed, // how far the hand is closed around the grip, where that is not how hard it presses
	Stick, Trackpad,
	TrackpadPress, // how hard, or 0 and 1
	Grip, Aim, Shake,
	SqueezePress, // the grip in place of a shoulder button, where there is no other
	Bumper, StickClick, A, B, X, Y, Up, Down, Left, Right, Menu, View,
	TriggerTouch, SqueezeTouch, BumperTouch, StickTouch, ATouch, BTouch, XTouch, YTouch, UpTouch, DownTouch, LeftTouch, RightTouch, MenuTouch, ViewTouch, TrackpadTouch, ThumbRestTouch
};
inline constexpr size_t HAND_ACTS = static_cast<size_t>(HandAct::ThumbRestTouch) + 1;

// A runtime refuses all places of a kind for a single one that it does not know. These can be done without.
enum class HandNeed : uint8_t { Always, Finer, Aim };

struct HandAction {
	HandAct      act;
	const char*  name; // for the runtime. A player's own bindings are kept by it: it does not change
	XrActionType type;
	PadButton    button; // that a press of it is, or NO_BUTTON. Of shoulders and sticks the left one: the right one's number comes after it
	uint32_t     part;   // HandPart, that a touch of it is; 0: it is no touch
	HandNeed     need;
};

// In HandAct's order.
extern const std::array<HandAction, HAND_ACTS> HAND_ACTIONS;

struct HandPlace {
	HandAct                    act;
	std::array<const char*, 2> at; // below the left and the right hand; null: it is not there
};

struct HandProfile {
	const char*                name;
	const char*                extension; // that has to be there for it; null: none
	std::span<const HandPlace> places;    // the same act may be at several, and a place may be for several
};

// For a headset whose controllers are none of these the runtime takes those that it finds the most alike.
extern const std::array<HandProfile, 11> HAND_PROFILES;

// What is to be done with a kind beyond its places.
struct HandKind {
	const char*         profile;            // null: any other
	const char*         headset  = nullptr; // and the name of headset and runtime (Runtime::Name) has this in it: for controllers that come under another kind's profile. Null: any
	const char*         called   = nullptr; // in the report. Null: the profile says enough
	const TrackpadRule* trackpad = nullptr; // null: it has none
	bool                presses_grip = false; // its grip tells how hard, and is a shoulder from a mark of ours on, not from the runtime's
	float               shake_hz = 0;       // 0: the runtime chooses
	bool                shapes   = false;   // its buttons bear shapes, not letters
	bool                no_menu  = false;   // nothing is known to arrive from its menu button: ControllersNow::no_menu
};
const HandKind& KindOf(std::string_view profile, std::string_view headset);

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_HANDPLACES_H_
