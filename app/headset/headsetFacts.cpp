#include "app/headset/headsetFacts.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace KytyLink {

namespace {

constexpr std::array<const char*, 3>          DEVICES_ARE = {"left hand", "right hand", "head"};
constexpr std::array<const char*, 2>          PARTS       = {"orientation", "position"};
constexpr std::array<XrSpaceLocationFlags, 2> VALID       = {XR_SPACE_LOCATION_ORIENTATION_VALID_BIT, XR_SPACE_LOCATION_POSITION_VALID_BIT};
constexpr std::array<XrSpaceLocationFlags, 2> TRACKED     = {XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT, XR_SPACE_LOCATION_POSITION_TRACKED_BIT};
constexpr uint32_t                            MOST_STATES = 8; // in one line

template <typename... T>
std::string Put(const char* format, T... values) {
	std::array<char, 200> text;
	std::snprintf(text.data(), text.size(), format, values...);
	return text.data();
}

double Seconds(uint64_t us) {
	return static_cast<double>(us) / 1e6;
}

const char* NameOf(XrSessionState state) {
	switch (state) {
		case XR_SESSION_STATE_IDLE: return "IDLE";
		case XR_SESSION_STATE_READY: return "READY";
		case XR_SESSION_STATE_SYNCHRONIZED: return "SYNCHRONIZED";
		case XR_SESSION_STATE_VISIBLE: return "VISIBLE";
		case XR_SESSION_STATE_FOCUSED: return "FOCUSED";
		case XR_SESSION_STATE_STOPPING: return "STOPPING";
		case XR_SESSION_STATE_LOSS_PENDING: return "LOSS_PENDING";
		case XR_SESSION_STATE_EXITING: return "EXITING";
		default: return "unknown";
	}
}

std::string NameOf(XrReferenceSpaceType type) {
	switch (type) {
		case XR_REFERENCE_SPACE_TYPE_VIEW: return "VIEW";
		case XR_REFERENCE_SPACE_TYPE_LOCAL: return "LOCAL";
		case XR_REFERENCE_SPACE_TYPE_STAGE: return "STAGE";
		default: return Put("space %d", static_cast<int>(type));
	}
}

} // namespace

// ---- One thing

void SeldomTold::Rest(uint64_t now_us) {
	while (m_may < AT_ONCE) {
		const uint64_t wait = AGAIN_US * (1 + m_told / AT_ONCE);
		if (now_us - m_since < wait) {
			return;
		}
		m_since += wait;
		m_may++;
	}
	m_since = now_us;
}

std::string SeldomTold::Say(std::string line, uint64_t now_us) {
	Rest(now_us);
	if (m_may == 0) {
		m_left_out += m_waits.empty() ? 0 : 1;
		m_waits       = std::move(line);
		m_waits_since = now_us;
		return {};
	}
	const uint32_t left_out = m_left_out + (m_waits.empty() ? 0 : 1);
	m_left_out              = 0;
	m_waits.clear();
	m_may--;
	m_told++;
	return left_out == 0 ? line : line + Put(" (%u changes before this were left out)", left_out);
}

std::string SeldomTold::TakeLate(uint64_t now_us, bool end) {
	Rest(now_us);
	if (m_waits.empty() || (m_may == 0 && !end)) {
		return {};
	}
	m_may -= m_may == 0 ? 0 : 1;
	m_told++;
	std::string line = std::exchange(m_waits, {}) + Put(" (so for %.1f s; %u changes before this were left out)", Seconds(now_us - m_waits_since), std::exchange(m_left_out, 0));
	return line;
}

void SeldomTold::Anew(uint64_t now_us) {
	m_may   = AT_ONCE;
	m_told  = 0;
	m_since = now_us;
}

// ---- All of them

void HeadsetFacts::Tell(std::string line) {
	if (line.empty() || m_full) {
		return;
	}
	// The same of both hands, as at each coming and going of the headset's own menu, is one line.
	if (const std::string_view right = "right hand", left = "left hand"; line.starts_with(right)) {
		const auto same = std::ranges::find_if(m_lines, [&](const std::string& other) { return other.starts_with(left) && std::string_view(other).substr(left.size()) == std::string_view(line).substr(right.size()); });
		if (same != m_lines.end()) {
			*same = "both hands" + line.substr(right.size());
			return;
		}
	}
	m_bytes += line.size();
	m_full = m_bytes > MOST_BYTES;
	m_lines.push_back(m_full ? "no more of this is written down: the report needs its room for the rest" : std::move(line));
}

void HeadsetFacts::Say(Topic topic, size_t which, std::string line) {
	Tell(m_topics[static_cast<size_t>(topic) + which].Say(std::move(line), m_now));
}

void HeadsetFacts::At(uint64_t now_us) {
	m_now = now_us;
	SayStates();
	for (auto& topic: m_topics) {
		if (topic.Waits()) {
			Tell(topic.TakeLate(m_now, false));
		}
	}
}

void HeadsetFacts::Finish() {
	SayStates();
	for (auto& topic: m_topics) {
		Tell(topic.TakeLate(m_now, true));
	}
}

void HeadsetFacts::Begin(bool knows_worn) {
	m_present = knows_worn ? Presence::NotYet : Presence::NotTold;
	m_speeds  = true;
	m_bytes   = 0;
	m_full    = false;
	for (auto& topic: m_topics) {
		topic.Anew(m_now);
	}
	m_wear.reset();
	m_known    = {};
	m_profiles = {};
	m_room.clear();
	for (auto& one: m_checked) {
		one.check.Forget();
	}
}

void HeadsetFacts::End() {
	SayStates();
	Say(Topic::Session, 0, "session: ended by this app");
}

// Those that come together make one line.
void HeadsetFacts::State(XrSessionState state) {
	if (m_states_count++ < MOST_STATES) {
		m_states += (m_states.empty() ? "session: " : ", ") + std::string(NameOf(state));
	}
}

void HeadsetFacts::SayStates() {
	if (m_states.empty()) {
		return;
	}
	const uint32_t more = m_states_count - std::min(m_states_count, MOST_STATES);
	m_states_count      = 0;
	Say(Topic::Session, 0, std::exchange(m_states, {}) + (more != 0 ? Put(" and %u more", more) : ""));
}

void HeadsetFacts::Worn(bool shows, bool worn) {
	const Wear now = {m_present, shows, worn};
	if (m_wear == now) {
		return;
	}
	m_wear = now;
	const std::array<const char*, 4> present = {"not told by this runtime", "not told yet", "yes", "no"};
	Say(Topic::Worn, 0, Put("presence: %s; pictures: %s; the app takes it for: %s", present[static_cast<size_t>(m_present)], shows ? "shown" : "not shown", worn ? "worn" : "not worn"));
}

// How it is turned, or where it is, and what became of it since it was not tracked any more.
std::string HeadsetFacts::Part(size_t part, const Known& before, Known& now) const {
	const bool  valid   = (now.flags & VALID[part]) != 0;
	const bool  tracked = (now.flags & TRACKED[part]) != 0;
	const char* is      = valid ? (tracked ? "valid and tracked" : "valid") : tracked ? "tracked and not valid" : "not valid";
	std::string since;
	auto&       lost_at = now.lost_at[part];
	lost_at             = before.lost_at[part];
	if (tracked && lost_at != 0) {
		since   = Put(" (again after %.2f s, valid all the time)", Seconds(m_now - lost_at));
		lost_at = 0;
	} else if (!tracked && (before.flags & TRACKED[part]) != 0) {
		since   = valid ? "" : " (both went at once)";
		lost_at = valid ? m_now : 0;
	} else if (!valid && lost_at != 0) {
		since   = Put(" (it was for %.2f s after it was not tracked any more)", Seconds(m_now - lost_at));
		lost_at = 0;
	}
	return std::string("; ") + PARTS[part] + " " + is + since;
}

void HeadsetFacts::See(Device device, Grip grip, const Sight& sight, XrSpace base, XrTime time) {
	const auto i     = static_cast<size_t>(device);
	auto&      known = m_known[i];
	if (!known.is || known.grip != grip || known.result != sight.result || known.flags != sight.flags || known.speeds != sight.speeds) {
		Known       now  = {true, grip, sight.result, sight.flags, sight.speeds, {}};
		std::string line = std::string(DEVICES_ARE[i]) + ": ";
		if (device != Device::Head) {
			line += grip == Grip::There ? "grip active" : grip == Grip::Missing ? "grip not active" : "grip not asked, without focus";
		}
		line += Part(0, known, now) + Part(1, known, now);
		const bool speed   = (sight.speeds & XR_SPACE_VELOCITY_LINEAR_VALID_BIT) != 0;
		const bool turning = (sight.speeds & XR_SPACE_VELOCITY_ANGULAR_VALID_BIT) != 0;
		line += speed && turning ? "; both speeds" : speed ? "; speed, no turning speed" : turning ? "; turning speed, no speed" : "; no speeds";
		line += XR_FAILED(sight.result) ? Put("; the call fails with %d", static_cast<int>(sight.result)) : "";
		if (const auto at = line.find(": ; "); at != std::string::npos) {
			line.erase(at + 2, 2);
		}
		known = now;
		Say(Topic::Place, i, std::move(line));
	}
	auto& checked = m_checked[i];
	if (checked.check.IsDone() || (grip != Grip::There && device != Device::Head)) {
		return;
	}
	if (std::exchange(checked.base, base) != base) {
		checked.check.Forget();
	}
	const auto has  = [&](XrSpaceLocationFlags all, XrSpaceVelocityFlags given) { return (sight.flags & all) == all && (sight.speeds & given) != 0; };
	const auto says = checked.check.See({.at_s    = static_cast<double>(time) / 1e9,
	                                     .pose    = sight.pose,
	                                     .speed   = sight.speed,
	                                     .turning = sight.turning,
	                                     .placed  = has(VALID[0] | VALID[1] | TRACKED[1], XR_SPACE_VELOCITY_LINEAR_VALID_BIT),
	                                     .turned  = has(VALID[0] | TRACKED[0], XR_SPACE_VELOCITY_ANGULAR_VALID_BIT)});
	for (const auto& line: says) {
		line.empty() ? void() : Say(Topic::Speeds, i, std::string(DEVICES_ARE[i]) + ": " + line);
	}
}

void HeadsetFacts::Profile(Device hand, std::string_view name) {
	const auto i = static_cast<size_t>(hand);
	if (m_profiles[i] == name) {
		return;
	}
	m_profiles[i] = name;
	if (!name.empty() && m_checked[i].profile != name) { // others, and they may be made otherwise
		m_checked[i] = {.check = {}, .profile = std::string(name), .base = XR_NULL_HANDLE};
	}
	Say(Topic::Profile, i, std::string(DEVICES_ARE[i]) + ": " + (name.empty() ? "no profile" : "profile " + std::string(name)));
}

void HeadsetFacts::NoSpeeds(XrResult result) {
	m_speeds = false;
	Say(Topic::NoSpeeds, 0, Put("speeds: not to be had, the call fails with %d when it is asked for them", static_cast<int>(result)));
}

void HeadsetFacts::Room(const std::string& result, const std::optional<XrExtent2Df>& size) {
	std::string room = "room: " + result + (size ? Put(", %.2f x %.2f m", static_cast<double>(size->width), static_cast<double>(size->height)) : "");
	if (room != m_room) {
		m_room = room;
		Say(Topic::Room, 0, std::move(room));
	}
}

void HeadsetFacts::RoomMoved(bool by_player, const std::optional<Pose>& head) {
	std::string line = by_player ? "the player has recentred" : "the room's middle has moved, and not to the player";
	if (head) {
		line += Put(": the head is at %.2f %.2f %.2f m in the room, turned by %.0f degrees", static_cast<double>(head->position[0]), static_cast<double>(head->position[1]),
		            static_cast<double>(head->position[2]), static_cast<double>(Heading(head->orientation) * 57.29578f));
	}
	Say(Topic::Moves, 0, std::move(line));
}

void HeadsetFacts::Moves(const XrEventDataReferenceSpaceChangePending& change, XrTime now) {
	SayStates(); // they came before it
	for (auto& one: m_checked) {
		one.check.Forget();
	}
	const auto& q     = change.poseInPreviousSpace.orientation;
	const auto& p     = change.poseInPreviousSpace.position;
	const float turn  = Heading({q.x, q.y, q.z, q.w}) * 57.29578f;
	std::string line  = NameOf(change.referenceSpaceType) + " changes";
	line += now != 0 && change.changeTime > now ? Put(" in %.3f s", static_cast<double>(change.changeTime - now) / 1e9) : " at once";
	line += change.poseValid == XR_TRUE ? Put(", with a pose: %.2f %.2f %.2f m from before, turned by %.0f degrees", static_cast<double>(p.x), static_cast<double>(p.y), static_cast<double>(p.z), static_cast<double>(turn))
	                                    : ", without a pose";
	Say(Topic::Moves, 0, std::move(line));
}

} // namespace KytyLink
