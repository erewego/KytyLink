#include "app/headset/headset.h"

#include "app/headset/poses.h"
#include "transport/sleeper.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <utility>

namespace KytyLink {

namespace {

constexpr float  LEAST_VIEW    = 0.1f; // tangents: less is no lens
constexpr float  MOST_VIEW     = 4;    // and more, 76 degrees to one side, nobody can draw flat
constexpr float  MOST_RATE_HZ  = 121;  // more costs more than it shows
constexpr float  LEAST_RATE_HZ = 71;   // less flickers so near to the eyes
constexpr float  RIGHT_ANGLE   = 1.5707963f;

// Where a player still is on the seat, though not in its middle.
constexpr float ELSEWHERE_M = 1;     // along the floor
constexpr float HIGHER_M    = 0.25f; // somebody who sits down comes down by twice that
constexpr float ASIDE       = RIGHT_ANGLE / 2;                // the pages' middle is so far from where the head looks: half of them is still to be seen
constexpr float OUT_OF_SIGHT = RIGHT_ANGLE * 80 / 90;         // and here nothing
constexpr float STILL_M     = 0.1f;
constexpr float    AT_MIDDLE_M  = 0.25f;           // so near to the room's middle, along the floor,
constexpr float    AHEAD        = RIGHT_ANGLE / 6; // and looking so nearly forward, is who has just recentred by it
constexpr uint32_t MOVING_LOOKS = 30;              // a runtime may say it some pictures before it is so
constexpr float    JUMP_M       = 0.1f;            // no head moves so far from one picture to the next,
constexpr float    JUMP         = RIGHT_ANGLE / 9; // or turns so: the room has moved
constexpr XrSpaceLocationFlags SEEN = PLACED | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;

float Between(float a, float b) {
	return std::abs(std::remainder(a - b, 4 * RIGHT_ANGLE));
}

float AlongFloor(const Vector3& a, const Vector3& b) {
	return std::hypot(a[0] - b[0], a[2] - b[2]);
}

// How far the head at this place and with this heading has to turn to look at the middle of the pages. All of it is given in the same.
float ToPages(const Pose& head, const Pose& seat) {
	const Vector3 pages = Joined(seat, {{0, 0, 0, 1}, {0, 0, -PAGES_AWAY_M}}).position;
	return Between(std::atan2(head.position[0] - pages[0], head.position[2] - pages[2]), Heading(head.orientation));
}

// Whether a head looks ahead at all: the one of somebody who is just putting it on may look at the floor, and that is no direction.
bool LooksAhead(const Pose& head) {
	return std::abs(Turned(head.orientation, {0, 0, -1})[1]) < 0.9f;
}

std::string Hz(float rate) {
	std::array<char, 24> text;
	std::snprintf(text.data(), text.size(), "%.1f Hz", static_cast<double>(rate));
	return text.data();
}

uint32_t InThousand(float rate) { // seconds
	return static_cast<uint32_t>(std::lround(rate * 1000));
}

constexpr Lenses SOME_LENSES = {1, 1, 1, 1, 0.032f}; // when nobody knows any

} // namespace

bool Headset::MakeSpace(XrReferenceSpaceType type, XrSpace& space) const {
	const XrReferenceSpaceCreateInfo info {XR_TYPE_REFERENCE_SPACE_CREATE_INFO, nullptr, type, {{0, 0, 0, 1}, {0, 0, 0}}};
	if (XR_FAILED(m_runtime->Calls().CreateReferenceSpace(m_session, &info, &space))) {
		space = XR_NULL_HANDLE;
	}
	return space != XR_NULL_HANDLE;
}

bool Headset::Begin(const Runtime& runtime, const Gpu& gpu, Error& error) {
	End();
	m_runtime = &runtime;
	if (runtime.Name() != m_found_with) { // another headset, perhaps
		m_found_with = runtime.Name();
		m_held = m_gives_most = 0;
	}
	const XrGraphicsBindingVulkanKHR graphics {XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR, nullptr, gpu.Instance(), gpu.Physical(), gpu.Device(), gpu.Family(), 0};
	const XrSessionCreateInfo        info {XR_TYPE_SESSION_CREATE_INFO, &graphics, 0, runtime.System()};
	if (const XrResult r = runtime.Calls().CreateSession(runtime.Instance(), &info, &m_session); XR_FAILED(r)) {
		m_session = XR_NULL_HANDLE;
		runtime.Say(error, "Headset not started", r);
		return false;
	}
	if (!MakeSpace(XR_REFERENCE_SPACE_TYPE_VIEW, m_head) || !MakeSpace(XR_REFERENCE_SPACE_TYPE_LOCAL, m_local)) {
		error.Set("No tracking");
		return false;
	}
	MakeSpace(XR_REFERENCE_SPACE_TYPE_STAGE, m_stage);
	m_facts.Begin(runtime.KnowsWorn());
	m_ask_room = true;
	AskRates();
	return m_controllers.Begin(runtime, m_session, error);
}

void Headset::AskRates() {
	const auto& xr    = m_runtime->Calls();
	uint32_t    count = 0;
	m_rates.clear();
	if (!m_runtime->Has(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME) || xr.EnumerateDisplayRefreshRatesFB == nullptr || xr.RequestDisplayRefreshRateFB == nullptr ||
	    xr.GetDisplayRefreshRateFB == nullptr || XR_FAILED(xr.EnumerateDisplayRefreshRatesFB(m_session, 0, &count, nullptr))) {
		return;
	}
	m_rates.resize(count);
	if (XR_FAILED(xr.EnumerateDisplayRefreshRatesFB(m_session, count, &count, m_rates.data())) || XR_FAILED(xr.GetDisplayRefreshRateFB(m_session, &m_usual))) {
		m_rates.clear();
	}
	std::erase_if(m_rates, [](float rate) { return !(rate > 0 && rate <= MOST_RATE_HZ); });
	std::ranges::sort(m_rates);
	if (!m_rates.empty() && m_rates.back() >= LEAST_RATE_HZ) {
		std::erase_if(m_rates, [](float rate) { return rate < LEAST_RATE_HZ; });
	}
	LeaveOutTooHigh();
}

// What was found out about this headset counts for the next title too.
void Headset::LeaveOutTooHigh() {
	if (m_gives_most != 0) {
		std::erase_if(m_rates, [this](float rate) { return InThousand(rate) > m_gives_most && !TrueRate::IsSame(InThousand(rate), m_gives_most); });
	}
}

uint32_t Headset::Rate() const {
	// Until it is measured anew the last one holds: what the runtime says was wrong before.
	return m_true.Rate() != 0 ? m_true.Rate() : m_held == 0 ? m_said : m_said == 0 ? m_held : std::min(m_held, m_said);
}

void Headset::AskRate(float rate) {
	const XrResult r = m_runtime->Calls().RequestDisplayRefreshRateFB(m_session, rate);
	m_asked          = rate != m_usual;
	m_wanted         = rate;
	m_twice          = false;
	m_true.Begin();
	Tell("asked for " + Hz(rate) + (XR_FAILED(r) ? ": " + m_runtime->Calls().Name(m_runtime->Instance(), r) : ""));
}

// One that takes itself for that fast already may see nothing new in the same wish: so it is taken back first.
void Headset::AskAgain() {
	m_runtime->Calls().RequestDisplayRefreshRateFB(m_session, 0);
	AskRate(m_wanted);
	m_twice = true;
}

// What was asked for is asked for once more when the display turns out to be slower, and then no more: the runtime has its reasons. So that the host is not told
// of a rate that is not to be had, that one counts as not there, and with it all that are above what the display does: else each of them would be tried, two seconds
// long, and at the next title once more.
void Headset::FollowRate() {
	const uint32_t rate = m_true.Rate();
	if (rate == 0) {
		return;
	}
	m_held       = TrueRate::IsSame(rate, m_said) ? 0 : rate;
	m_gives_most = rate > m_gives_most && !TrueRate::IsSame(rate, m_gives_most) ? 0 : m_gives_most; // it does more after all: the next session has the whole list again
	if (!TrueRate::IsSame(rate, m_told)) {
		m_told = rate;
		Tell("the display runs at " + Hz(static_cast<float>(rate) / 1000) + (rate != m_said ? ", and " + Hz(static_cast<float>(m_said) / 1000) + " is what is said" : ""));
	}
	const auto wanted = std::ranges::find(m_rates, m_wanted);
	if (wanted == m_rates.end() || rate >= InThousand(m_wanted) || TrueRate::IsSame(rate, InThousand(m_wanted))) {
		return;
	}
	if (!m_twice) {
		AskAgain();
		return;
	}
	m_gives_most = rate;
	LeaveOutTooHigh();
	Tell(Hz(m_wanted) + " is not given, nor any above " + Hz(static_cast<float>(rate) / 1000));
}

void Headset::Tell(const std::string& news) {
	m_rate_news += (m_rate_news.empty() ? "" : "; ") + news;
}

uint32_t Headset::MostRate() const {
	return m_rates.empty() ? 0 : InThousand(m_rates.back());
}

void Headset::Pace(uint32_t title, bool works) {
	if (m_state != State::Runs || m_paced == std::pair(title, works)) {
		return;
	}
	const auto  before = std::exchange(m_paced, std::pair(title, works)).value_or(std::pair(0u, false));
	const auto& xr     = m_runtime->Calls();
	if (!m_rates.empty() && (title != before.first || (title == 0 && m_asked))) {
		const float wanted = static_cast<float>(title) / 1000;
		const auto  whole  = [&](float rate) { return rate >= wanted * 0.99f && std::abs(rate / wanted - std::round(rate / wanted)) < 0.01f; };
		const auto  even   = std::ranges::find_if(m_rates, whole);
		const auto  enough = std::ranges::find_if(m_rates, [&](float rate) { return rate >= wanted * 0.99f; });
		const float rate   = title == 0 ? m_usual : even != m_rates.end() ? *even : enough != m_rates.end() ? *enough : m_rates.back();
		if (rate != m_wanted) {
			AskRate(rate);
		}
	}
	if (m_runtime->Has(XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME) && xr.PerfSettingsSetPerformanceLevelEXT != nullptr) {
		const auto level = title != 0 || works ? XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT : XR_PERF_SETTINGS_LEVEL_SUSTAINED_LOW_EXT;
		xr.PerfSettingsSetPerformanceLevelEXT(m_session, XR_PERF_SETTINGS_DOMAIN_CPU_EXT, level);
		xr.PerfSettingsSetPerformanceLevelEXT(m_session, XR_PERF_SETTINGS_DOMAIN_GPU_EXT, level);
	}
}

void Headset::End() {
	if (m_session != XR_NULL_HANDLE) { // and with it all its spaces
		if (m_asked) { // what comes after us is to find it as we did
			m_runtime->Calls().RequestDisplayRefreshRateFB(m_session, m_usual);
		}
		m_runtime->Calls().DestroySession(m_session);
		m_facts.End();
	}
	m_controllers.End();
	m_session     = XR_NULL_HANDLE;
	m_head        = XR_NULL_HANDLE;
	m_local       = XR_NULL_HANDLE;
	m_stage       = XR_NULL_HANDLE;
	m_seat        = XR_NULL_HANDLE;
	m_seat_before = XR_NULL_HANDLE;
	m_state       = State::Rests;
	m_move    = Move::No;
	m_seen_at = m_moved_at = 0;
	m_in_room_before.reset();
	m_away_at = 0;
	m_in_room = m_to_head = m_recentred = m_focused = m_begun = m_shows = m_other_hands = false;
	m_present                                            = true;
	m_asked = m_may_follow                               = false;
	m_still_at = m_unseen_at                             = 0;
	m_sat_at                                             = 0;
	m_worn_at                                            = 0;
	m_time                                               = 0;
	m_said                                               = 0;
	m_let_at                                             = 0;
	m_told                                               = 0;
	m_wanted                                             = 0;
	m_twice                                              = false;
	m_refused_now                                        = 0;
	m_lenses                                             = {};
	m_ask_room                                           = false;
	m_room                                               = {};
	m_ask_room_from                                      = 0;
	m_true.Begin();
	m_rates.clear();
	m_paced.reset();
	// (m_number counts on: the pictures that were drawn for the last session may still be on their way.)
}

void Headset::Changed(XrSessionState state) {
	const auto& xr = m_runtime->Calls();
	m_focused      = state == XR_SESSION_STATE_FOCUSED;
	m_had_focus    = m_had_focus || m_focused;
	m_ask_room     = m_ask_room || m_focused; // the player may have drawn it anew meanwhile
	m_facts.State(state);
	switch (state) {
		case XR_SESSION_STATE_READY: {
			const XrSessionBeginInfo begin {XR_TYPE_SESSION_BEGIN_INFO, nullptr, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO};
			m_state = XR_SUCCEEDED(xr.BeginSession(m_session, &begin)) ? State::Runs : State::Lost;
			// Some choose a rate of their own when an app comes, whatever they say.
			if (m_state == State::Runs && !m_rates.empty()) {
				AskRate(m_wanted != 0 ? m_wanted : m_usual);
			}
			break;
		}
		case XR_SESSION_STATE_STOPPING:
			xr.EndSession(m_session);
			m_state   = State::Rests;
			m_worn_at = 0;
			m_begun   = false;
			m_time    = 0;
			m_let_at  = 0;
			m_paced.reset(); // the next one may begin with the usual again
			break;
		case XR_SESSION_STATE_EXITING: m_state = State::Over; break;
		case XR_SESSION_STATE_LOSS_PENDING: m_state = State::Lost; break;
		default: break;
	}
}

Headset::State Headset::Listen() {
	while (m_state != State::Over && m_state != State::Lost) {
		XrEventDataBuffer event {XR_TYPE_EVENT_DATA_BUFFER};
		const XrResult    r = m_runtime->Calls().PollEvent(m_runtime->Instance(), &event);
		if (XR_FAILED(r)) {
			m_state = State::Lost;
		}
		if (r != XR_SUCCESS) {
			break;
		}
		switch (event.type) {
			case XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING: m_state = State::Lost; break;
			case XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED: Changed(reinterpret_cast<const XrEventDataSessionStateChanged&>(event).state); break;
			case XR_TYPE_EVENT_DATA_USER_PRESENCE_CHANGED_EXT:
				m_present = reinterpret_cast<const XrEventDataUserPresenceChangedEXT&>(event).isUserPresent == XR_TRUE;
				m_facts.Present(m_present);
				break;
			case XR_TYPE_EVENT_DATA_DISPLAY_REFRESH_RATE_CHANGED_FB: {
				const auto& change = reinterpret_cast<const XrEventDataDisplayRefreshRateChangedFB&>(event);
				Tell("it went from " + Hz(change.fromDisplayRefreshRate) + " to " + Hz(change.toDisplayRefreshRate));
				m_true.Begin();
				break;
			}
			case XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED:
				m_controllers.ProfileChanged();
				m_other_hands = true;
				break;
			case XR_TYPE_EVENT_DATA_INTERACTION_RENDER_MODELS_CHANGED_EXT: m_other_hands = true; break;
			case XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING: {
				const auto& change = reinterpret_cast<const XrEventDataReferenceSpaceChangePending&>(event);
				m_facts.Moves(change, m_time);
				m_ask_room_from = std::max({m_ask_room_from, change.changeTime, XrTime {1}});
				SpaceChanges(change);
				break;
			}
			default: break;
		}
	}
	m_focused = m_focused && m_state == State::Runs;
	return m_state;
}

bool Headset::Wait() {
	XrFrameState          next {XR_TYPE_FRAME_STATE};
	const XrFrameWaitInfo info {XR_TYPE_FRAME_WAIT_INFO};
	const uint64_t        done_at = NowUs();
	if (XR_FAILED(m_runtime->Calls().WaitFrame(m_session, &info, &next))) {
		m_state = State::Lost;
		return false;
	}
	const bool     seen = m_shows && next.shouldRender == XR_TRUE;
	const uint64_t now  = NowUs();
	m_said              = next.predictedDisplayPeriod > 0 ? static_cast<uint32_t>(1000000000000 / next.predictedDisplayPeriod) : m_said;
	if (seen && m_let_at != 0) {
		m_true.Let(now - m_let_at, done_at - m_let_at, m_said);
		FollowRate();
	}
	m_let_at = now;
	const XrDuration period = Rate() != 0 ? 1000000000000 / Rate() : 0;
	const XrDuration since  = next.predictedDisplayTime - m_time;
	if (seen && m_time != 0 && period > 0 && since > period * 3 / 2 && since < period * 100) {
		m_missed += static_cast<uint64_t>((since + period / 2) / period - 1);
	}
	m_time  = next.predictedDisplayTime;
	m_shows = next.shouldRender == XR_TRUE;
	return true;
}

bool Headset::BeginPicture() {
	const XrFrameBeginInfo info {XR_TYPE_FRAME_BEGIN_INFO};
	m_begun = XR_SUCCEEDED(m_runtime->Calls().BeginFrame(m_session, &info));
	m_state = m_begun ? m_state : State::Lost;
	return m_begun;
}

bool Headset::EndPicture(std::span<const XrCompositionLayerBaseHeader* const> layers) {
	if (!std::exchange(m_begun, false)) {
		return true;
	}
	XrFrameEndInfo info {XR_TYPE_FRAME_END_INFO, nullptr, m_time, m_runtime->Blend(), static_cast<uint32_t>(layers.size()), layers.data()};
	XrResult       r = m_runtime->Calls().EndFrame(m_session, &info);
	if (XR_SUCCEEDED(r)) {
		m_refused_now = 0;
		return true;
	}
	if (r != XR_ERROR_SESSION_LOST && r != XR_ERROR_INSTANCE_LOST && ++m_refused_now < MOST_REFUSED) {
		// It does not like something in this one, and the next may be right. The picture has to be ended all the same: without anything in it.
		info.layerCount = 0;
		m_runtime->Calls().EndFrame(m_session, &info);
		return true;
	}
	m_state = State::Lost;
	return false;
}

bool Headset::Eyes(std::array<XrView, 2>& eyes, XrSpace from) const {
	const XrViewLocateInfo info {XR_TYPE_VIEW_LOCATE_INFO, nullptr, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, m_time, from};
	XrViewState            state {XR_TYPE_VIEW_STATE};
	uint32_t               count = 0;
	eyes                         = {{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}};
	return XR_SUCCEEDED(m_runtime->Calls().LocateViews(m_session, &info, &state, 2, &count, eyes.data())) && count == 2 &&
	       (state.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT) != 0;
}

// One field of view for both eyes, the larger one on each side: titles draw both alike, one the mirror of the other, and both straight ahead. Where the displays
// are turned outwards, what they show is wider than that straight ahead: it is measured at the four corners.
void Headset::MeasureLenses() {
	std::array<XrView, 2> eyes;
	if (!Eyes(eyes, m_head)) {
		return;
	}
	const auto& a = eyes[LEFT].pose.position;
	const auto& b = eyes[RIGHT].pose.position;
	Lenses      lenses {0, 0, 0, 0, std::hypot(a.x - b.x, a.y - b.y, a.z - b.z) / 2};
	for (const size_t eye: {LEFT, RIGHT}) {
		const auto& fov = eyes[eye].fov;
		for (const float across: {fov.angleLeft, fov.angleRight}) {
			for (const float up: {fov.angleUp, fov.angleDown}) {
				const Vector3 to    = Turned(FromXr(eyes[eye].pose).orientation, {std::tan(across), std::tan(up), -1});
				const auto    ahead = [&](float side) { return std::clamp(side / std::max(-to[2], 1e-3f), 0.0f, MOST_VIEW); };
				const float   outer = eye == LEFT ? -to[0] : to[0];
				lenses.out          = std::max(lenses.out, ahead(outer));
				lenses.in           = std::max(lenses.in, ahead(-outer));
				lenses.top          = std::max(lenses.top, ahead(to[1]));
				lenses.bottom       = std::max(lenses.bottom, ahead(-to[1]));
			}
		}
	}
	if (KytyLink::IsRight(lenses)) {
		m_lenses = lenses;
	}
}

// Whether the player has gone from the seat, and arrived where he is now. `head` and `seat` in the same.
bool Headset::HasMoved(const Pose& head, const Pose& seat, uint64_t now_us) {
	const auto& p = head.position;
	if (m_still_at == 0 || std::hypot(p[0] - m_still[0], p[1] - m_still[1], p[2] - m_still[2]) > STILL_M) {
		m_still    = p;
		m_still_at = now_us;
	}
	if (!LooksAhead(head)) {
		return false;
	}
	m_unseen_at          = ToPages(head, seat) <= OUT_OF_SIGHT ? 0 : m_unseen_at != 0 ? m_unseen_at : now_us;
	const bool     gone  = AlongFloor(p, seat.position) > ELSEWHERE_M || std::abs(p[1] - seat.position[1]) > HIGHER_M;
	const uint64_t still = now_us - m_still_at;
	return still > STILL_US && (gone || (m_unseen_at != 0 && now_us - m_unseen_at > AWAY_US));
}

// Both may change at once: then the one that says where straight ahead is counts.
void Headset::SpaceChanges(const XrEventDataReferenceSpaceChangePending& change) {
	const bool local = change.referenceSpaceType == XR_REFERENCE_SPACE_TYPE_LOCAL;
	const auto now   = NowUs();
	// Who has just put it on, or was just found again, has not recentred by the room: that is the runtime, which knows the room again.
	const bool room = change.referenceSpaceType == XR_REFERENCE_SPACE_TYPE_STAGE && m_in_room && m_move != Move::ToLocal && m_seen_at != 0 && now - m_seen_at > SETTLES_US;
	if ((local || room) && m_seat != XR_NULL_HANDLE && now - m_sat_at > SETTLES_US) {
		m_move      = local ? Move::ToLocal : Move::ToRoom;
		m_move_from = change.changeTime;
		m_looks     = 0;
		m_jumped    = false;
		m_repeats   = now - m_moved_at <= AGAIN_US;
	}
}

// When it is first worn, when the player recentres, and when he has moved and may be followed. The place and the direction count, never a tilt.
void Headset::Sit(uint64_t now_us) {
	const auto& xr     = m_runtime->Calls();
	const bool  first  = m_seat == XR_NULL_HANDLE;
	bool        wanted = !first && m_move != Move::No && m_time >= m_move_from;
	if (!first && !wanted && !m_may_follow) {
		m_still_at = m_unseen_at = 0;
		return;
	}
	// A runtime may have a room and not know, or not know yet, where it is: then its own idea of straight ahead does.
	auto type = XR_REFERENCE_SPACE_TYPE_STAGE;
	auto head = m_stage != XR_NULL_HANDLE ? Locate(xr, m_head, m_stage, m_time, PLACED) : std::nullopt;
	if (!head) {
		type = XR_REFERENCE_SPACE_TYPE_LOCAL;
		head = Locate(xr, m_head, m_local, m_time, PLACED);
	}
	// The room's middle also moves when a runtime finds the room again or the player walks into another one: then the seat stays the place in it that it was.
	if (wanted && m_move == Move::ToRoom) {
		// Who was there before and is there still has recentred, too, unless that is what was just said; but first it could be that the room is yet to move.
		const bool last  = ++m_looks == MOVING_LOOKS;
		const bool jumps = head && m_in_room_before &&
		                   (AlongFloor(head->position, m_in_room_before->position) > JUMP_M || std::abs(Between(Heading(head->orientation), Heading(m_in_room_before->orientation))) > JUMP);
		m_jumped = m_jumped || jumps;
		wanted = (m_jumped || (last && !m_repeats)) && head && type == XR_REFERENCE_SPACE_TYPE_STAGE && AlongFloor(head->position, {}) < AT_MIDDLE_M && std::abs(Heading(head->orientation)) < AHEAD;
		if (wanted || last) {
			m_facts.RoomMoved(wanted, head);
			m_move = wanted ? m_move : Move::No;
		}
		if (!wanted && !m_may_follow) {
			return;
		}
	}
	const XrSpace room = type == XR_REFERENCE_SPACE_TYPE_STAGE ? m_stage : m_local;
	const auto    here = first || (wanted && m_move == Move::ToRoom) ? Pose {} : !wanted ? Locate(xr, m_seat, room, m_time, PLACED) : m_move == Move::ToHead ? head : Locate(xr, m_local, room, m_time, PLACED);
	if (!head || !here || (!first && !wanted && !HasMoved(*head, *here, now_us))) {
		return;
	}
	Pose at = Upright(Heading(here->orientation), {here->position[0], head->position[1], here->position[2]});
	if (!wanted) {
		if (AlongFloor(head->position, at.position) > ELSEWHERE_M) {
			at.position = head->position; // the direction of the room, or the one from before, is still good if the player looks that way
		}
		if (LooksAhead(*head) && ToPages(*head, at) > ASIDE) {
			at = Upright(Heading(head->orientation), head->position);
		}
	}
	const XrReferenceSpaceCreateInfo info {XR_TYPE_REFERENCE_SPACE_CREATE_INFO, nullptr, type, ToXr(at)};
	XrSpace                          made = XR_NULL_HANDLE;
	if (XR_FAILED(xr.CreateReferenceSpace(m_session, &info, &made))) {
		return;
	}
	if (m_seat_before != XR_NULL_HANDLE) {
		xr.DestroySpace(m_seat_before);
	}
	m_seat_before = std::exchange(m_seat, made);
	m_seat_from   = m_number;
	m_sat_at      = first ? now_us : m_sat_at;
	m_moved_at    = wanted && m_move != Move::ToHead ? now_us : m_moved_at;
	m_in_room     = type == XR_REFERENCE_SPACE_TYPE_STAGE;
	m_recentred   = !first;
	m_move        = wanted ? Move::No : m_move;
	m_still_at = m_unseen_at = 0;
}

// How large the room is, for the host and the report: it is asked for at the start, when a space has moved and when the player comes back.
void Headset::AskRoom() {
	const bool moved = m_ask_room_from != 0 && (m_state != State::Runs || m_time >= m_ask_room_from);
	if (!m_ask_room && !moved) {
		return;
	}
	m_ask_room       = false;
	m_ask_room_from  = moved ? 0 : m_ask_room_from;
	const auto& xr   = m_runtime->Calls();
	XrExtent2Df size = {};
	if (xr.GetReferenceSpaceBoundsRect == nullptr) {
		m_facts.Room("this runtime has no call for its size", {});
		return;
	}
	const XrResult r = xr.GetReferenceSpaceBoundsRect(m_session, XR_REFERENCE_SPACE_TYPE_STAGE, &size);
	m_facts.Room(xr.Name(m_runtime->Instance(), r), size);
	// (Another success says that there are no bounds.)
	const auto mm = [](float metres) { return metres > 0 && metres * 1000 <= static_cast<float>(MOST_ROOM_MM) ? static_cast<uint32_t>(std::lround(metres * 1000)) : 0; };
	m_room        = r == XR_SUCCESS ? CheckedRoom({mm(size.width), mm(size.height)}) : RoomSize {};
}

HeadsetState Headset::Read(ControllersNow& controllers) {
	HeadsetState state;
	state.number = ++m_number;
	controllers  = {};
	const uint64_t now   = NowUs();
	const bool     asked = std::exchange(m_to_head, false);
	m_facts.At(now);
	if (m_session != XR_NULL_HANDLE) {
		AskRoom();
	}
	if (m_state != State::Runs) {
		m_session != XR_NULL_HANDLE ? m_facts.Worn(false, false) : void();
		return state;
	}
	const auto& xr     = m_runtime->Calls();
	m_worn_at          = (m_runtime->KnowsWorn() ? m_present : m_shows) ? now : m_worn_at;
	state.worn         = m_worn_at != 0 && now - m_worn_at < LINGERS_US;
	m_facts.Worn(m_shows, state.worn);
	if (state.worn) {
		if (asked && m_move != Move::ToLocal) { // (that is about to come)
			m_move      = Move::ToHead;
			m_move_from = 0;
		}
		Sit(now);
		m_move = m_move == Move::ToHead ? Move::No : m_move;
	}
	m_seen_at        = !state.worn || !Locate(m_runtime->Calls(), m_head, m_local, m_time, SEEN) ? 0 : m_seen_at != 0 ? m_seen_at : now;
	m_in_room_before = m_stage != XR_NULL_HANDLE ? Locate(m_runtime->Calls(), m_head, m_stage, m_time, PLACED) : std::nullopt;
	MeasureLenses();
	Sight sight;
	state.head         = Locate(xr, m_head, m_seat, m_time, TURNED, m_facts, sight);
	if (m_seat != XR_NULL_HANDLE) {
		m_facts.See(HeadsetFacts::Device::Head, HeadsetFacts::Grip::There, sight, m_seat, m_time);
	}
	state.seat_in_room = Locate(xr, m_seat, m_stage, m_time, PLACED);
	if (m_lenses != Lenses {}) {
		state.lenses = m_lenses;
	}
	controllers    = m_controllers.Read(m_focused, Seat(), m_head, m_time, m_facts);
	state.hands[0] = controllers.hands[0].grip;
	state.hands[1] = controllers.hands[1].grip;
	state.aims[0]  = controllers.hands[0].aim;
	state.aims[1]  = controllers.hands[1].aim;
	state.gaze     = controllers.gaze;
	if (controllers.asked && state.worn) {
		const auto is   = [](const ControllersNow::Hand& hand) { return !hand.there ? HandIs::Missing : !hand.grip ? HandIs::Unseen : hand.sure ? HandIs::Seen : HandIs::Guessed; };
		state.hands_are = {is(controllers.hands[0]), is(controllers.hands[1])};
	}
	return state;
}

bool Headset::Covered(bool worn, uint64_t now_us) {
	if (!m_had_focus || (worn && m_focused)) {
		m_away_at = 0;
		return false;
	}
	m_away_at = m_away_at != 0 ? m_away_at : now_us;
	return now_us - m_away_at >= COVERS_US;
}

XrSpace Headset::PlaceEyes(uint64_t state, const std::optional<Pose>& head, const Lenses& drawn_for, std::array<XrPosef, 2>& poses, std::array<XrFovf, 2>& views) const {
	const auto            can_be = [](const Lenses& l) { return l.out + l.in > LEAST_VIEW && l.top + l.bottom > LEAST_VIEW; };
	const Lenses&         lenses = can_be(drawn_for) ? drawn_for : can_be(m_lenses) ? m_lenses : SOME_LENSES;
	std::array<XrView, 2> eyes;
	const bool            known = Eyes(eyes, m_head);
	for (size_t i = 0; i < 2; i++) {
		// Its place alone: a title draws both eyes straight ahead, also for displays that are turned outwards.
		const float   side = i == LEFT ? -lenses.eye_offset_m : lenses.eye_offset_m;
		const Pose    eye  = {{0, 0, 0, 1}, known ? FromXr(eyes[i].pose).position : Vector3 {side, 0, 0}};
		poses[i]       = ToXr(head ? Joined(*head, eye) : eye);
		views[i]       = {std::atan(i == LEFT ? -lenses.out : -lenses.in), std::atan(i == LEFT ? lenses.in : lenses.out), std::atan(lenses.top), std::atan(-lenses.bottom)};
	}
	if (!head || m_seat == XR_NULL_HANDLE) {
		return m_head;
	}
	return state < m_seat_from && m_seat_before != XR_NULL_HANDLE ? m_seat_before : m_seat;
}

} // namespace KytyLink
