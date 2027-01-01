#ifndef KYTYLINK_APP_HEADSET_HEADSETFACTS_H_
#define KYTYLINK_APP_HEADSET_HEADSETFACTS_H_

#include "app/headset/poses.h"
#include "app/headset/speedCheck.h"

#ifndef XR_NO_PROTOTYPES
#define XR_NO_PROTOTYPES
#endif
#include <openxr/openxr.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace KytyLink {

// All that the runtime says about a place, also when it is too little to be used.
struct Sight {
	XrResult             result = XR_SUCCESS;
	XrSpaceLocationFlags flags  = 0;
	XrSpaceVelocityFlags speeds = 0; // which of the two are given
	Pose                 pose;
	Vector3              speed   = {}; // m/s, and
	Vector3              turning = {}; // rad/s, both along the axes of where it is seen from
};

// One thing that the report tells when it changes. When it changes all the time it is told ever more seldom: how it is now, and how many changes were left out.
class SeldomTold {
public:
	// How it is now. The line for the report, or empty: that has to wait.
	std::string Say(std::string line, uint64_t now_us);
	// The one that waits, when its turn has come, or at once at the `end`.
	std::string        TakeLate(uint64_t now_us, bool end);
	void               Anew(uint64_t now_us); // from now on as at first. What waits goes on waiting
	[[nodiscard]] bool Waits() const { return !m_waits.empty(); }

private:
	static constexpr uint32_t AT_ONCE  = 10;       // lines in a row
	static constexpr uint64_t AGAIN_US = 10000000; // then one each 10 s, after ten more one each 20 s, and so on

	void Rest(uint64_t now_us);

	uint32_t    m_may      = AT_ONCE;
	uint64_t    m_since    = 0; // m_may was counted up to there
	uint32_t    m_told     = 0;
	uint32_t    m_left_out = 0;
	std::string m_waits;
	uint64_t    m_waits_since = 0;
};

// What the headset's runtime really does, for the report: the specification leaves much of it open, and no maker writes it down. It only looks on. Each thing is
// told when it changes, and all of it together has an end in each session, so that the report has room for the rest, and for the sessions after it.
class HeadsetFacts {
public:
	enum class Device : uint8_t { Left, Right, Head };
	// Of a hand: whether the runtime says that a controller is there.
	enum class Grip : uint8_t {
		Unasked, // nobody can say: the controllers are not for this app now
		Missing,
		There
	};

	// So late it is now, for all that comes. Each refresh; also what had to wait is told here.
	void At(uint64_t now_us);
	void Begin(bool knows_worn); // a session, and
	void End();
	// All that is to be told by itself is, also what still waits.
	void                     Finish();
	std::vector<std::string> Take() { return std::exchange(m_lines, {}); } // since the last call

	void State(XrSessionState state);
	void Present(bool is) { m_present = is ? Presence::Yes : Presence::No; }
	void Worn(bool shows, bool worn); // pictures are shown, and what the app makes of it. Each refresh
	// Each refresh. `base`: what it is seen from; another one, or another place for it, and the speeds are looked at anew.
	void See(Device device, Grip grip, const Sight& sight, XrSpace base, XrTime time);
	void Profile(Device hand, std::string_view name); // empty: none
	// Places are not to be had together with speeds: then they are not asked for any more.
	void               NoSpeeds(XrResult result);
	[[nodiscard]] bool AsksSpeeds() const { return m_speeds; }
	void Room(const std::string& result, const std::optional<XrExtent2Df>& size);
	// Whether that was the player, who has recentred, and where the head is in the room since.
	void RoomMoved(bool by_player, const std::optional<Pose>& head);
	void Moves(const XrEventDataReferenceSpaceChangePending& change, XrTime now); // a space

	static constexpr size_t MOST_BYTES = size_t {32} << 10u; // in a session, of 256 KB that the report has for the latest ones

private:
	static constexpr size_t DEVICES = 3;
	enum class Topic : uint8_t { Session, Worn, Place, Profile = Place + DEVICES, Speeds = Profile + DEVICES, NoSpeeds = Speeds + DEVICES, Room, Moves, Count };
	enum class Presence : uint8_t { NotTold, NotYet, Yes, No };

	struct Wear {
		Presence present = Presence::NotTold;
		bool     shows   = false;
		bool     worn    = false;

		bool operator==(const Wear&) const = default;
	};
	// Of a device, as it was told last.
	struct Known {
		bool                    is     = false;
		Grip                    grip   = Grip::Unasked;
		XrResult                result = XR_SUCCESS;
		XrSpaceLocationFlags    flags  = 0;
		XrSpaceVelocityFlags    speeds = 0;
		std::array<uint64_t, 2> lost_at = {}; // when it was not tracked any more, how it is turned and where it is. 0: it is, or it is not even valid
	};
	struct Checked {
		SpeedCheck  check;
		std::string profile; // of these controllers
		XrSpace     base = XR_NULL_HANDLE;
	};

	void        Say(Topic topic, size_t which, std::string line);
	void        Tell(std::string line);
	void        SayStates();
	std::string Part(size_t part, const Known& before, Known& now) const;

	uint64_t                 m_now = 0;
	std::vector<std::string> m_lines;
	size_t                   m_bytes = 0;
	bool                     m_full  = false;

	std::array<SeldomTold, static_cast<size_t>(Topic::Count)> m_topics;

	std::string                m_states; // that came since the last refresh
	uint32_t                   m_states_count = 0;
	Presence                   m_present = Presence::NotTold;
	bool                       m_speeds  = true;
	std::optional<Wear>        m_wear;
	std::array<Known, DEVICES>   m_known;
	std::array<Checked, DEVICES> m_checked;
	std::array<std::optional<std::string>, 2> m_profiles;
	std::string                m_room;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_HEADSETFACTS_H_
