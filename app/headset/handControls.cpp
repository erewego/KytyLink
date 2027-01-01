#include "app/headset/handControls.h"

#include "app/headset/poses.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace KytyLink {

namespace {

constexpr std::array<const char*, 2> HANDS = {"/user/hand/left", "/user/hand/right"};

// Of a number that is pressed or not, for grips that tell how hard and for a hand that is around one.
constexpr float PRESSED = 0.5f;
constexpr float LET_GO  = 0.4f;

constexpr float    OTHER_STRENGTH = 0.04f; // less than that is no news for a motor
constexpr uint64_t AGAIN_US       = 24000;

// For one place that it does not know a runtime refuses all of a kind, and does not say which it was. So less is tried, until it takes them.
struct Try {
	bool        finer;
	bool        aim;
	const char* name;
};
constexpr std::array<Try, 4> TRIES = {{
    {true, true, "all places"},
    {false, true, "without touch and the grip's second stage"},
    {true, false, "without aim"},
    {false, false, "without all of these"},
}};

bool Wants(const Try& what, HandNeed need) {
	return (need != HandNeed::Finer || what.finer) && (need != HandNeed::Aim || what.aim);
}

} // namespace

Pose FromXr(const XrPosef& p) {
	return {{p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w}, {p.position.x, p.position.y, p.position.z}};
}

XrPosef ToXr(const Pose& p) {
	return {{p.orientation[0], p.orientation[1], p.orientation[2], p.orientation[3]}, {p.position[0], p.position[1], p.position[2]}};
}

namespace {

std::optional<Pose> PoseOf(const XrSpaceLocation& at, XrSpaceLocationFlags need) {
	if ((at.locationFlags & need) != need) {
		return std::nullopt;
	}
	Pose pose = FromXr(at.pose);
	if ((at.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) == 0) {
		pose.position = {};
	}
	return IsRight(pose) ? std::optional(pose) : std::nullopt;
}

} // namespace

std::optional<Pose> Locate(const XrCalls& calls, XrSpace what, XrSpace base, XrTime time, XrSpaceLocationFlags need) {
	XrSpaceLocation at {XR_TYPE_SPACE_LOCATION};
	return what == XR_NULL_HANDLE || base == XR_NULL_HANDLE || XR_FAILED(calls.LocateSpace(what, base, time, &at)) ? std::nullopt : PoseOf(at, need);
}

std::optional<Pose> Locate(const XrCalls& calls, XrSpace what, XrSpace base, XrTime time, XrSpaceLocationFlags need, HeadsetFacts& facts, Sight& sight) {
	sight = {};
	if (what == XR_NULL_HANDLE || base == XR_NULL_HANDLE) {
		return std::nullopt;
	}
	XrSpaceVelocity speeds {XR_TYPE_SPACE_VELOCITY};
	XrSpaceLocation at {XR_TYPE_SPACE_LOCATION, facts.AsksSpeeds() ? &speeds : nullptr};
	sight.result = calls.LocateSpace(what, base, time, &at);
	if (XR_FAILED(sight.result) && at.next != nullptr) { // the place is needed, and they are not
		const XrResult with = sight.result;
		at                  = {XR_TYPE_SPACE_LOCATION};
		speeds              = {XR_TYPE_SPACE_VELOCITY};
		sight.result        = calls.LocateSpace(what, base, time, &at);
		XR_SUCCEEDED(sight.result) ? facts.NoSpeeds(with) : void();
	}
	if (XR_FAILED(sight.result)) {
		return std::nullopt;
	}
	sight.flags   = at.locationFlags;
	sight.speeds  = speeds.velocityFlags;
	sight.pose    = FromXr(at.pose);
	sight.speed   = {speeds.linearVelocity.x, speeds.linearVelocity.y, speeds.linearVelocity.z};
	sight.turning = {speeds.angularVelocity.x, speeds.angularVelocity.y, speeds.angularVelocity.z};
	return PoseOf(at, need);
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

XrResult HandControls::Suggest(const HandProfile& profile, const std::function<bool(HandNeed)>& wants) const {
	const auto&                           xr = m_runtime->Calls();
	std::vector<XrActionSuggestedBinding> bindings;
	for (const auto& place: profile.places) {
		for (size_t hand = 0; hand < 2 && wants(HAND_ACTIONS[static_cast<size_t>(place.act)].need); hand++) {
			if (place.at[hand] != nullptr) {
				auto& binding = bindings.emplace_back(XrActionSuggestedBinding {ActionOf(place.act), XR_NULL_PATH});
				if (const XrResult r = xr.StringToPath(m_runtime->Instance(), (std::string(HANDS[hand]) + "/" + place.at[hand]).c_str(), &binding.binding); XR_FAILED(r)) {
					return r;
				}
			}
		}
	}
	XrInteractionProfileSuggestedBinding info {XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
	if (const XrResult r = xr.StringToPath(m_runtime->Instance(), profile.name, &info.interactionProfile); XR_FAILED(r)) {
		return r;
	}
	info.countSuggestedBindings = static_cast<uint32_t>(bindings.size());
	info.suggestedBindings      = bindings.data();
	return xr.SuggestInteractionProfileBindings(m_runtime->Instance(), &info);
}

// One that the runtime does not know at all is of no matter.
void HandControls::Offer(const HandProfile& profile) {
	const auto  has = [&](HandNeed need) { return std::ranges::any_of(profile.places, [&](const HandPlace& p) { return HAND_ACTIONS[static_cast<size_t>(p.act)].need == need; }); };
	std::string refused;
	for (const Try& what: TRIES) {
		if ((!what.finer && !has(HandNeed::Finer)) || (!what.aim && !has(HandNeed::Aim))) {
			continue; // there is nothing to leave out: it was tried already
		}
		const XrResult r = Suggest(profile, [&](HandNeed need) { return Wants(what, need); });
		if (XR_SUCCEEDED(r)) {
			if (!refused.empty()) {
				m_news.push_back(refused + what.name + ": taken");
			}
			return;
		}
		refused += (refused.empty() ? std::string(profile.name) + ": " : "") + what.name + ": " + m_runtime->Calls().Name(m_runtime->Instance(), r) + "; ";
	}
	m_news.push_back(refused + "it is not used");
}

bool HandControls::Begin(const Runtime& runtime, XrSession session, Error& error) {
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
	for (const auto& action: HAND_ACTIONS) {
		if (!Make(m_actions[static_cast<size_t>(action.act)], action.name, action.type, true, error)) {
			return false;
		}
	}
	for (const auto& profile: HAND_PROFILES) {
		if (profile.extension == nullptr || runtime.Has(profile.extension)) {
			Offer(profile);
		}
	}
	if (runtime.FollowsEyes() && !FollowEyes(error)) {
		return false;
	}
	XrActionSpaceCreateInfo space {XR_TYPE_ACTION_SPACE_CREATE_INFO};
	space.poseInActionSpace.orientation.w = 1;
	for (size_t i = 0; i < 2; i++) {
		space.subactionPath = m_hands[i];
		space.action        = ActionOf(HandAct::Grip);
		if (XR_SUCCEEDED(r = xr.CreateActionSpace(session, &space, &m_grips[i]))) {
			space.action = ActionOf(HandAct::Aim);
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
	if (!Make(action, "gaze", XR_ACTION_TYPE_POSE_INPUT, false, error)) {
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

std::optional<float> HandControls::ReadNumber(HandAct act, size_t hand) const {
	const XrActionStateGetInfo which {XR_TYPE_ACTION_STATE_GET_INFO, nullptr, ActionOf(act), m_hands[hand]};
	XrActionStateFloat         state {XR_TYPE_ACTION_STATE_FLOAT};
	if (XR_FAILED(m_runtime->Calls().GetActionStateFloat(m_session, &which, &state)) || state.isActive != XR_TRUE) {
		return std::nullopt;
	}
	return std::isfinite(state.currentState) ? std::clamp(state.currentState, 0.0f, 1.0f) : 0.0f;
}

std::array<float, 2> HandControls::ReadStick(HandAct act, size_t hand) const {
	const XrActionStateGetInfo which {XR_TYPE_ACTION_STATE_GET_INFO, nullptr, ActionOf(act), m_hands[hand]};
	XrActionStateVector2f      state {XR_TYPE_ACTION_STATE_VECTOR2F};
	if (XR_FAILED(m_runtime->Calls().GetActionStateVector2f(m_session, &which, &state)) || state.isActive != XR_TRUE || !std::isfinite(state.currentState.x) || !std::isfinite(state.currentState.y)) {
		return {};
	}
	return {std::clamp(state.currentState.x, -1.0f, 1.0f), std::clamp(state.currentState.y, -1.0f, 1.0f)};
}

// Buttons and what is touched. What a controller does not have is not active.
void HandControls::ReadParts(size_t i, ControllersNow& now) const {
	auto& hand = now.hands[i];
	for (const auto& action: HAND_ACTIONS) {
		if (action.type != XR_ACTION_TYPE_BOOLEAN_INPUT) {
			continue;
		}
		const XrActionStateGetInfo which {XR_TYPE_ACTION_STATE_GET_INFO, nullptr, ActionOf(action.act), m_hands[i]};
		XrActionStateBoolean       state {XR_TYPE_ACTION_STATE_BOOLEAN};
		if (XR_FAILED(m_runtime->Calls().GetActionStateBoolean(m_session, &which, &state)) || state.isActive != XR_TRUE) {
			continue;
		}
		const bool on = state.currentState == XR_TRUE;
		if (action.part != 0) {
			hand.feels |= action.part;
			hand.felt |= on ? action.part : 0;
			continue;
		}
		const bool     sided = action.button == PadButton::LeftShoulder || action.button == PadButton::LeftStick;
		const uint32_t bit   = 1u << (static_cast<uint32_t>(action.button) + (sided && i == RIGHT ? 1 : 0));
		if (action.act != HandAct::SqueezePress) {
			hand.has |= bit;
		} else if (hand.grip_is == GripKind::Unknown) {
			hand.grip_is = GripKind::Click;
		}
		now.held |= on ? bit : 0;
	}
}

// After the parts: it needs to know whether a finger is on it.
void HandControls::ReadTrackpad(size_t i, XrTime time, ControllersNow& now) {
	const auto* const rule  = m_kinds[i]->trackpad;
	const auto        press = rule != nullptr ? ReadNumber(HandAct::TrackpadPress, i) : std::nullopt;
	if (!press) {
		return;
	}
	auto&      hand  = now.hands[i];
	const auto at    = ReadStick(HandAct::Trackpad, i);
	const bool feels = (hand.feels & PART_TRACKPAD) != 0;
	const auto is    = m_trackpads[i].Take(*rule, i, {.on = (feels ? (hand.felt & PART_TRACKPAD) != 0 : at != std::array<float, 2> {}) || *press > 0, .x = at[0], .y = at[1], .press = *press}, time);
	const auto bit   = [](PadButton b) { return b == NO_BUTTON ? 0u : 1u << static_cast<uint32_t>(b); };
	hand.has |= bit(rule->middle_is[i]) | bit(rule->lower_is[i]) | bit(rule->upper_is[i]);
	now.held |= bit(is.button);
	if (rule->stick) {
		hand.stick_x = is.stick_x;
		hand.stick_y = is.stick_y;
	}
}

void HandControls::ReadHand(size_t i, XrTime time, ControllersNow& now) {
	auto& hand   = now.hands[i];
	hand.trigger = ReadNumber(HandAct::Trigger, i).value_or(0);
	if (const auto squeeze = ReadNumber(HandAct::Squeeze, i)) {
		const auto second = ReadNumber(HandAct::SecondStage, i);
		hand.squeeze      = *squeeze;
		hand.second       = second.value_or(0);
		hand.grip_is      = second ? GripKind::TwoStages : GripKind::Value;
		m_pressed[i]      = m_kinds[i]->presses_grip && *squeeze >= (m_pressed[i] ? LET_GO : PRESSED);
		now.held |= m_pressed[i] ? 1u << (static_cast<uint32_t>(PadButton::LeftShoulder) + (i == RIGHT ? 1 : 0)) : 0;
	}
	const auto stick = ReadStick(HandAct::Stick, i);
	hand.stick_x     = stick[0];
	hand.stick_y     = stick[1];
	ReadParts(i, now);
	if (const auto closed = ReadNumber(HandAct::Closed, i)) {
		m_closed[i] = *closed >= (m_closed[i] ? LET_GO : PRESSED);
		hand.feels |= PART_GRIP;
		hand.felt |= m_closed[i] ? uint32_t {PART_GRIP} : 0;
	}
	ReadTrackpad(i, time, now);
}

// Once for each kind: what its grip tells.
void HandControls::NoteGrip(size_t hand, const ControllersNow::Hand& now) {
	if (now.grip_is == GripKind::Unknown || now.grip_is == GripKind::Click || m_profile.empty() || std::ranges::find(m_noted, m_profile) != m_noted.end()) {
		return;
	}
	auto& notes = m_notes[hand];
	if (notes.See({.feels = (now.feels & PART_GRIP) != 0, .touched = (now.felt & PART_GRIP) != 0, .value = now.squeeze, .stages = now.grip_is == GripKind::TwoStages, .second = now.second >= 0.5f})) {
		m_news.push_back(m_profile + (hand == LEFT ? ", the left grip: " : ", the right grip: ") + notes.Line());
		m_noted.push_back(m_profile);
		m_notes = {};
	}
}

ControllersNow HandControls::Read(bool focused, XrSpace seat, XrSpace head, XrTime time, HeadsetFacts& facts) {
	const auto&    xr = m_runtime->Calls();
	ControllersNow now;
	now.profile    = m_profile;
	now.at_ns      = time;
	now.other_seat = std::exchange(m_seat, seat) != seat;
	const XrActiveActionSet active {m_set, XR_NULL_PATH};
	const XrActionsSyncInfo sync {XR_TYPE_ACTIONS_SYNC_INFO, nullptr, 1, &active};
	Sight                   sight;
	const auto              note = [&](size_t hand, HeadsetFacts::Grip grip) { facts.See(hand == LEFT ? HeadsetFacts::Device::Left : HeadsetFacts::Device::Right, grip, sight, seat, time); };
	if (!focused || xr.SyncActions(m_session, &sync) != XR_SUCCESS) {
		m_trackpads = {};
		m_pressed = m_closed = {};
		for (size_t i = 0; i < 2; i++) {
			Locate(xr, m_grips[i], seat, time, PLACED, facts, sight);
			note(i, HeadsetFacts::Grip::Unasked);
		}
		return now;
	}
	uint32_t seen = 0;
	for (size_t i = 0; i < 2; i++) {
		const XrActionStateGetInfo which {XR_TYPE_ACTION_STATE_GET_INFO, nullptr, ActionOf(HandAct::Grip), m_hands[i]};
		XrActionStatePose          there {XR_TYPE_ACTION_STATE_POSE};
		now.hands[i].there = XR_SUCCEEDED(xr.GetActionStatePose(m_session, &which, &there)) && there.isActive == XR_TRUE;
		seen |= now.hands[i].there ? 1u << i : 0;
	}
	if (seen != m_seen || m_ask) { // before the rest is read, which goes by their kind
		m_seen = seen;
		AskProfile(facts);
	}
	now.profile = m_profile;
	for (size_t i = 0; i < 2; i++) {
		auto& hand = now.hands[i];
		if (!hand.there) {
			m_trackpads[i] = {};
			m_pressed[i] = m_closed[i] = false;
			Locate(xr, m_grips[i], seat, time, PLACED, facts, sight);
			note(i, HeadsetFacts::Grip::Missing);
			continue;
		}
		now.shapes  = now.shapes || m_kinds[i]->shapes;
		now.no_menu = now.no_menu || m_kinds[i]->no_menu;
		ReadHand(i, time, now);
		const auto grip = Locate(xr, m_grips[i], seat, time, TURNED, facts, sight);
		Sight      aim_sight;
		const auto aim = Locate(xr, m_aims[i], seat, time, TURNED, facts, aim_sight);
		hand.grip      = (sight.flags & PLACED) == PLACED ? grip : std::nullopt;
		hand.sure      = hand.grip && (sight.flags & TRACKED) == TRACKED;
		hand.aim       = (aim_sight.flags & PLACED) == PLACED ? aim : std::nullopt;
		// (by the grip with a runtime that does not tell where it points, as on the pages. Both turn alike: they are one thing)
		if (const auto& points = aim ? aim : grip; points && ((aim ? aim_sight : sight).flags & XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT) != 0) {
			hand.points = points->orientation;
		}
		if ((sight.speeds & XR_SPACE_VELOCITY_ANGULAR_VALID_BIT) != 0) {
			hand.turning = sight.turning;
		}
		note(i, HeadsetFacts::Grip::There);
	}
	if (now.no_menu && !m_menu_came && (now.held & 1u << static_cast<uint32_t>(PadButton::Start)) != 0) {
		m_menu_came = true;
		m_news.push_back(m_profile + ": the menu button arrives, and the sticks do not stand in for it any more");
	}
	now.no_menu = now.no_menu && !m_menu_came;
	for (size_t i = 0; i < 2; i++) {
		NoteGrip(i, now.hands[i]);
	}
	if (const auto eyes = Locate(xr, m_gaze, head, time, TURNED | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT)) {
		now.gaze = Turned(eyes->orientation, {0, 0, -1});
	}
	now.asked = true;
	return now;
}

std::string HandControls::ProfileOf(size_t hand) const {
	const auto&                          xr = m_runtime->Calls();
	XrInteractionProfileState            state {XR_TYPE_INTERACTION_PROFILE_STATE};
	std::array<char, XR_MAX_PATH_LENGTH> name = {};
	uint32_t                             size = 0;
	const bool                           is   = XR_SUCCEEDED(xr.GetCurrentInteractionProfile(m_session, m_hands[hand], &state)) && state.interactionProfile != XR_NULL_PATH &&
	                XR_SUCCEEDED(xr.PathToString(m_runtime->Instance(), state.interactionProfile, static_cast<uint32_t>(name.size()), &size, name.data()));
	return is ? name.data() : "";
}

void HandControls::AskProfile(HeadsetFacts& facts) {
	m_ask            = false;
	const auto left  = ProfileOf(LEFT);
	const auto right = ProfileOf(RIGHT);
	facts.Profile(HeadsetFacts::Device::Left, left);
	facts.Profile(HeadsetFacts::Device::Right, right);
	for (size_t i = 0; i < 2; i++) {
		const auto& kind = KindOf(i == LEFT ? left : right, m_runtime->Name());
		if (m_kinds[i] != &kind) {
			m_kinds[i]     = &kind;
			m_trackpads[i] = {};
			m_pressed[i] = m_closed[i] = false;
		}
	}
	const auto& name = right.empty() ? left : right;
	if (!name.empty() && m_profile != name) {
		m_profile   = name;
		m_notes     = {};
		m_menu_came = false;
		if (const auto* const called = m_kinds[right.empty() ? LEFT : RIGHT]->called; called != nullptr) {
			m_news.push_back(m_profile + ": " + called);
		}
	}
}

void HandControls::Shake(const std::array<float, 2>& strengths, uint64_t now_us) {
	const auto& xr = m_runtime->Calls();
	for (size_t i = 0; i < 2; i++) {
		const auto               turn = m_drives[i].Next(strengths[i], now_us);
		const XrHapticActionInfo where {XR_TYPE_HAPTIC_ACTION_INFO, nullptr, ActionOf(HandAct::Shake), m_hands[i]};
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
		shake.frequency = m_kinds[i]->shake_hz > 0 ? m_kinds[i]->shake_hz : XR_FREQUENCY_UNSPECIFIED;
		shake.amplitude = std::min(turn.strength, 1.0f);
		xr.ApplyHapticFeedback(m_session, &where, reinterpret_cast<const XrHapticBaseHeader*>(&shake));
	}
}

} // namespace KytyLink
