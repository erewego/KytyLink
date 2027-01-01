#ifndef KYTYLINK_PROTOCOL_HEADSETSTATE_H_
#define KYTYLINK_PROTOCOL_HEADSETSTATE_H_

#include "protocol/pads.h"
#include "protocol/pose.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace KytyLink {

// The kind of its datagrams on the input channel; the pads have those below.
inline constexpr uint8_t HEADSET_KIND = 64;
static_assert(PadKind(MAX_PADS - 1) < HEADSET_KIND);

// A controller, as the headset has it now. Each says more than the one before.
enum class HandIs : uint8_t {
	Missing, // switched off, asleep or not there
	Unseen,  // there, and nobody knows where: no camera has seen it for a while
	Guessed, // its place is where it was last, or where it can be expected
	Seen
};

// Where the player is and looks, for each picture the headset shows. What its controllers have pressed is not here: they are a pad like any
// other. Poses are from the player's seat: its forward, at head height.
struct HeadsetState {
	uint64_t                            number       = 0; // from 1 up; PictureFacts::headset_state names it
	bool                                worn         = false;
	std::optional<Pose>                 head         = {}; // where it will be when the picture is shown
	std::optional<Pose>                 seat_in_room = {}; // the room's middle and forward, or where the player recentred
	std::array<std::optional<Pose>, 2>  hands        = {}; // left, right, as they hold; none: not there or not seen
	std::array<std::optional<Pose>, 2>  aims         = {}; // where they point, along -z; none also: the runtime does not tell. Never the one above in its place
	std::optional<std::array<float, 3>> gaze         = {}; // a direction as the head sees it, of length 1
	std::optional<Lenses>               lenses       = {}; // none: not measured yet
	std::optional<std::array<HandIs, 2>> hands_are   = {}; // left, right; none: nobody can say, as the headset's own menu has them or nobody wears it

	bool operator==(const HeadsetState&) const = default;
};

// The size, or 0: a number in it cannot be, or it does not fit. Reading refuses the same, and leaves an empty one.
size_t WriteHeadsetState(const HeadsetState& state, std::span<uint8_t> out);
bool   ReadHeadsetState(std::span<const uint8_t> in, HeadsetState& state);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_HEADSETSTATE_H_
