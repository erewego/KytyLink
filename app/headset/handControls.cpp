#include "app/headset/handControls.h"

#include "app/headset/poses.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace KytyLink {

namespace {

constexpr std::array<const char*, 2> HANDS = {"/user/hand/left", "/user/hand/right"};

constexpr float    OTHER_STRENGTH = 0.04f; // less than that is no news for a motor
constexpr uint64_t AGAIN_US       = 24000;

} // namespace

// An action and its places on the kinds of controllers, left and right. Null: it has none there.
struct HandControls::Place {
	const char*                name;
	XrActionType               type;
	PadButton                  button;
	std::array<const char*, 2> frame;
	std::array<const char*, 2> touch;
	std::array<const char*, 2> simple;
};

namespace {

constexpr auto NUMBER = XR_ACTION_TYPE_FLOAT_INPUT;
constexpr auto BUTTON = XR_ACTION_TYPE_BOOLEAN_INPUT;
constexpr auto POSE   = XR_ACTION_TYPE_POSE_INPUT;
constexpr auto NONE   = PadButton {PAD_BUTTONS};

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

} // namespace

struct HandControls::Profile {
	const char* name;
	const char* extension; // that has to be there for it; null: none
	std::array<const char*, 2> Place::*places;

	// Touch's grips are shoulders: it has no others, and most titles use those more.
	static constexpr std::array<Place, 17> PLACES = {{
	    {"trigger", NUMBER, NONE, Both("input/trigger/value"), Both("input/trigger/value"), Both("input/select/click")},
	    {"squeeze", NUMBER, NONE, Both("input/squeeze/value"), {}, {}},
	    {"stick", XR_ACTION_TYPE_VECTOR2F_INPUT, NONE, Both("input/thumbstick"), Both("input/thumbstick"), {}},
	    {"grip", POSE, NONE, Both("input/grip/pose"), Both("input/grip/pose"), Both("input/grip/pose")},
	    {"aim", POSE, NONE, Both("input/aim/pose"), Both("input/aim/pose"), Both("input/aim/pose")},
	    {"shake", XR_ACTION_TYPE_VIBRATION_OUTPUT, NONE, Both("output/haptic"), Both("output/haptic"), Both("output/haptic")},
	    {"a", BUTTON, PadButton::South, Right("input/a/click"), Right("input/a/click"), {}},
	    {"b", BUTTON, PadButton::East, Right("input/b/click"), Right("input/b/click"), {}},
	    {"x", BUTTON, PadButton::West, Right("input/x/click"), Left("input/x/click"), {}},
	    {"y", BUTTON, PadButton::North, Right("input/y/click"), Left("input/y/click"), {}},
	    {"up", BUTTON, PadButton::Up, Left("input/dpad_up/click"), {}, {}},
	    {"down", BUTTON, PadButton::Down, Left("input/dpad_down/click"), {}, {}},
	    {"left", BUTTON, PadButton::Left, Left("input/dpad_left/click"), {}, {}},
	    {"right", BUTTON, PadButton::Right, Left("input/dpad_right/click"), {}, {}},
	    {"menu", BUTTON, PadButton::Start, Right("input/menu/click"), Left("input/menu/click"), Both("input/menu/click")},
	    {"view", BUTTON, PadButton::Back, Left("input/view/click"), {}, {}},
	    {"bumper", BUTTON, PadButton::LeftShoulder, Both("input/bumper/click"), Both("input/squeeze/value"), {}}, // and the right one
	}};
	static constexpr Place STICK_CLICK = {"stick_click", BUTTON, PadButton::LeftStick, Both("input/thumbstick/click"), Both("input/thumbstick/click"), {}};

	static constexpr size_t COUNT = PLACES.size() + 1;
	static constexpr const Place& Of(size_t i) { return i < PLACES.size() ? PLACES[i] : STICK_CLICK; }

	// For a headset whose controllers are none of these the runtime takes those that it finds the most alike.
	static const std::array<Profile, 4> ALL;
};

const std::array<HandControls::Profile, 4> HandControls::Profile::ALL = {{
    {"/interaction_profiles/valve/frame_controller_valve", FRAME_CONTROLLERS, &Place::frame},
    {"/interaction_profiles/oculus/touch_controller", nullptr, &Place::touch},
    {"/interaction_profiles/meta/touch_controller_plus", XR_META_TOUCH_CONTROLLER_PLUS_EXTENSION_NAME, &Place::touch},
    {"/interaction_profiles/khr/simple_controller", nullptr, &Place::simple},
}};

Pose FromXr(const XrPosef& p) {
	return {{p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w}, {p.position.x, p.position.y, p.position.z}};
}

XrPosef ToXr(const Pose& p) {
	return {{p.orientation[0], p.orientation[1], p.orientation[2], p.orientation[3]}, {p.position[0], p.position[1], p.position[2]}};
}

std::optional<Pose> Locate(const XrCalls& calls, XrSpace what, XrSpace base, XrTime time, XrSpaceLocationFlags need) {
	XrSpaceLocation at {XR_TYPE_SPACE_LOCATION};
	if (what == XR_NULL_HANDLE || base == XR_NULL_HANDLE || XR_FAILED(calls.LocateSpace(what, base, time, &at)) || (at.locationFlags & need) != need) {
		return std::nullopt;
	}
	Pose pose = FromXr(at.pose);
	if ((at.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) == 0) {
		pose.position = {};
	}
	return IsRight(pose) ? std::optional(pose) : std::nullopt;
}

bool HandControls::Make(XrAction& action, const char* name, XrActionType type, bool hands, Error& error) {
	XrActionCreateInfo info {XR_TYPE_ACTION_CREATE_INFO};
	info.actionType = type;
	std::snprintf(info.actionName, sizeof(info.actionName), "%s", name);
	std::snprintf(info.localizedActionName, sizeof(info.localizedActionName), "%s", name);
	if (hands) {
		info.countSubactionPaths = 2;
		info.subactionPaths      = m_hands.data();
	}
	if (const XrResult r = m_runtime->Calls().CreateAction(m_set, &info, &action); XR_FAILED(r)) {
		m_runtime->Say(error, "No controllers", r);
		return false;
	}
	return true;
}

bool HandControls::Suggest(const Profile& profile, bool aim) {
	const auto&                           xr = m_runtime->Calls();
	std::vector<XrActionSuggestedBinding> bindings;
	for (size_t i = 0; i < Profile::COUNT; i++) {
		for (size_t hand = 0; hand < 2 && (aim || i != AIM); hand++) {
			const char* place = (Profile::Of(i).*profile.places)[hand];
			XrPath      path  = XR_NULL_PATH;
			if (place != nullptr && XR_SUCCEEDED(xr.StringToPath(m_runtime->Instance(), (std::string(HANDS[hand]) + "/" + place).c_str(), &path))) {
				bindings.push_back({m_actions[i], path});
			}
		}
	}
	XrInteractionProfileSuggestedBinding info {XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
	if (XR_FAILED(xr.StringToPath(m_runtime->Instance(), profile.name, &info.interactionProfile))) {
		return false;
	}
	info.countSuggestedBindings = static_cast<uint32_t>(bindings.size());
	info.suggestedBindings      = bindings.data();
	return XR_SUCCEEDED(xr.SuggestInteractionProfileBindings(m_runtime->Instance(), &info));
}

bool HandControls::Begin(const Runtime& runtime, XrSession session, Error& error) {
	static_assert(Profile::COUNT <= MOST_ACTIONS);
	End();
	m_runtime      = &runtime;
	m_session      = session;
	const auto& xr = runtime.Calls();
	for (size_t i = 0; i < 2; i++) {
		xr.StringToPath(runtime.Instance(), HANDS[i], &m_hands[i]);
	}
	XrActionSetCreateInfo set {XR_TYPE_ACTION_SET_CREATE_INFO};
	std::snprintf(set.actionSetName, sizeof(set.actionSetName), "player");
	std::snprintf(set.localizedActionSetName, sizeof(set.localizedActionSetName), "Player");
	XrResult r = xr.CreateActionSet(runtime.Instance(), &set, &m_set);
	if (XR_FAILED(r)) {
		m_set = XR_NULL_HANDLE;
		runtime.Say(error, "No controllers", r);
		return false;
	}
	for (size_t i = 0; i < Profile::COUNT; i++) {
		if (!Make(m_actions[i], Profile::Of(i).name, Profile::Of(i).type, true, error)) {
			return false;
		}
	}
	for (const auto& profile: Profile::ALL) { // one that the runtime does not know is of no matter
		if ((profile.extension == nullptr || runtime.Has(profile.extension)) && !Suggest(profile, true)) {
			Suggest(profile, false);
		}
	}
	if (runtime.FollowsEyes() && !FollowEyes(error)) {
		return false;
	}
	XrActionSpaceCreateInfo space {XR_TYPE_ACTION_SPACE_CREATE_INFO};
	space.poseInActionSpace.orientation.w = 1;
	for (size_t i = 0; i < 2; i++) {
		space.subactionPath = m_hands[i];
		space.action        = m_actions[GRIP];
		if (XR_SUCCEEDED(r = xr.CreateActionSpace(session, &space, &m_grips[i]))) {
			space.action = m_actions[AIM];
			r            = xr.CreateActionSpace(session, &space, &m_aims[i]);
		}
		if (XR_FAILED(r)) {
			runtime.Say(error, "No controllers", r);
			return false;
		}
	}
	const XrSessionActionSetsAttachInfo attach {XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO, nullptr, 1, &m_set};
	if (XR_FAILED(r = xr.AttachSessionActionSets(session, &attach))) {
		runtime.Say(error, "No controllers", r);
		return false;
	}
	return true;
}

bool HandControls::FollowEyes(Error& error) {
	const auto& xr     = m_runtime->Calls();
	XrAction    action = XR_NULL_HANDLE;
	if (!Make(action, "gaze", POSE, false, error)) {
		return false;
	}
	XrActionSuggestedBinding             binding {action, XR_NULL_PATH};
	XrInteractionProfileSuggestedBinding info {XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING, nullptr, XR_NULL_PATH, 1, &binding};
	xr.StringToPath(m_runtime->Instance(), "/user/eyes_ext/input/gaze_ext/pose", &binding.binding);
	xr.StringToPath(m_runtime->Instance(), "/interaction_profiles/ext/eye_gaze_interaction", &info.interactionProfile);
	XrActionSpaceCreateInfo space {XR_TYPE_ACTION_SPACE_CREATE_INFO, nullptr, action};
	space.poseInActionSpace.orientation.w = 1;
	if (XR_FAILED(xr.SuggestInteractionProfileBindings(m_runtime->Instance(), &info)) || XR_FAILED(xr.CreateActionSpace(m_session, &space, &m_gaze))) {
		m_gaze = XR_NULL_HANDLE; // the rest is of use without it
	}
	return true;
}

void HandControls::End() {
	*this = {};
}

float HandControls::ReadNumber(Action action, size_t hand) const {
	const XrActionStateGetInfo which {XR_TYPE_ACTION_STATE_GET_INFO, nullptr, m_actions[action], m_hands[hand]};
	XrActionStateFloat         state {XR_TYPE_ACTION_STATE_FLOAT};
	const bool there = XR_SUCCEEDED(m_runtime->Calls().GetActionStateFloat(m_session, &which, &state)) && state.isActive == XR_TRUE;
	return there && std::isfinite(state.currentState) ? std::clamp(state.currentState, 0.0f, 1.0f) : 0.0f;
}

ControllersNow HandControls::Read(bool focused, XrSpace seat, XrSpace head, XrTime time) {
	const auto&    xr = m_runtime->Calls();
	ControllersNow now;
	now.profile = m_profile;
	const XrActiveActionSet active {m_set, XR_NULL_PATH};
	const XrActionsSyncInfo sync {XR_TYPE_ACTIONS_SYNC_INFO, nullptr, 1, &active};
	if (!focused || xr.SyncActions(m_session, &sync) != XR_SUCCESS) {
		return now;
	}
	uint32_t seen = 0;
	for (size_t i = 0; i < 2; i++) {
		auto&                hand = now.hands[i];
		XrActionStateGetInfo which {XR_TYPE_ACTION_STATE_GET_INFO, nullptr, m_actions[GRIP], m_hands[i]};
		XrActionStatePose    there {XR_TYPE_ACTION_STATE_POSE};
		if (XR_FAILED(xr.GetActionStatePose(m_session, &which, &there)) || there.isActive != XR_TRUE) {
			continue;
		}
		seen |= 1u << i;
		hand.there   = true;
		hand.trigger = ReadNumber(TRIGGER, i);
		hand.squeeze = ReadNumber(SQUEEZE, i);
		which.action = m_actions[STICK];
		XrActionStateVector2f stick {XR_TYPE_ACTION_STATE_VECTOR2F};
		if (XR_SUCCEEDED(xr.GetActionStateVector2f(m_session, &which, &stick)) && stick.isActive == XR_TRUE && std::isfinite(stick.currentState.x) &&
		    std::isfinite(stick.currentState.y)) {
			hand.stick_x = std::clamp(stick.currentState.x, -1.0f, 1.0f);
			hand.stick_y = std::clamp(stick.currentState.y, -1.0f, 1.0f);
		}
		for (size_t a = BUTTONS; a < Profile::COUNT; a++) {
			which.action = m_actions[a];
			XrActionStateBoolean state {XR_TYPE_ACTION_STATE_BOOLEAN};
			if (XR_FAILED(xr.GetActionStateBoolean(m_session, &which, &state)) || state.isActive != XR_TRUE) {
				continue;
			}
			// Shoulders and sticks are there on both sides, and the right one's number comes after the left one's.
			const PadButton button = Profile::Of(a).button;
			const bool      sided  = button == PadButton::LeftShoulder || button == PadButton::LeftStick;
			const uint32_t  bit    = 1u << (static_cast<uint32_t>(button) + (sided && i == RIGHT ? 1 : 0));
			now.has |= bit;
			now.held |= state.currentState == XR_TRUE ? bit : 0;
		}
		hand.grip = Locate(xr, m_grips[i], seat, time, PLACED);
		hand.aim  = Locate(xr, m_aims[i], seat, time, PLACED);
		hand.aim  = hand.aim ? hand.aim : hand.grip;
	}
	if (seen != m_seen || m_ask) {
		m_seen = seen;
		AskProfile();
		now.profile = m_profile;
	}
	if (const auto eyes = Locate(xr, m_gaze, head, time, TURNED | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT)) {
		now.gaze = Turned(eyes->orientation, {0, 0, -1});
	}
	return now;
}

void HandControls::AskProfile() {
	const auto& xr = m_runtime->Calls();
	m_ask          = false;
	for (const size_t hand: {RIGHT, LEFT}) {
		XrInteractionProfileState             state {XR_TYPE_INTERACTION_PROFILE_STATE};
		std::array<char, XR_MAX_PATH_LENGTH>  name = {};
		uint32_t                              size = 0;
		if (XR_SUCCEEDED(xr.GetCurrentInteractionProfile(m_session, m_hands[hand], &state)) && state.interactionProfile != XR_NULL_PATH &&
		    XR_SUCCEEDED(xr.PathToString(m_runtime->Instance(), state.interactionProfile, static_cast<uint32_t>(name.size()), &size, name.data()))) {
			m_profile = name.data();
			return;
		}
	}
}

void HandControls::Shake(const std::array<float, 2>& strengths, uint64_t now_us) {
	const auto& xr = m_runtime->Calls();
	for (size_t i = 0; i < 2; i++) {
		const auto               turn = m_drives[i].Next(strengths[i], now_us);
		const XrHapticActionInfo where {XR_TYPE_HAPTIC_ACTION_INFO, nullptr, m_actions[SHAKE], m_hands[i]};
		if (turn.strength <= 0) {
			if (m_driven[i] > 0) {
				xr.StopHapticFeedback(m_session, &where);
			}
			m_driven[i] = 0;
			continue;
		}
		if (std::abs(turn.strength - m_driven[i]) < OTHER_STRENGTH && now_us - m_driven_at[i] < AGAIN_US) {
			continue;
		}
		m_driven[i]    = turn.strength;
		m_driven_at[i] = now_us;
		XrHapticVibration shake {XR_TYPE_HAPTIC_VIBRATION};
		shake.duration  = XrDuration {turn.us} * 1000;
		shake.frequency = XR_FREQUENCY_UNSPECIFIED;
		shake.amplitude = std::min(turn.strength, 1.0f);
		xr.ApplyHapticFeedback(m_session, &where, reinterpret_cast<const XrHapticBaseHeader*>(&shake));
	}
}

} // namespace KytyLink
