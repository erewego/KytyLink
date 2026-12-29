#ifndef KYTYLINK_APP_PADS_WHICHPADS_H_
#define KYTYLINK_APP_PADS_WHICHPADS_H_

#include "protocol/pads.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace KytyLink {

inline constexpr uint16_t VALVE             = 0x28de;
inline constexpr uint16_t STEAM_VIRTUAL_PAD = 0x11ff; // Steam's own number for a pad that it makes. SDL gives the real pad's when Steam says it

struct PadSeen {
	PadWay   way     = PadWay::Direct;
	uint16_t maker   = 0;
	uint16_t product = 0;
};

// With Steam running, one pad can be there twice: itself, and as the pad that Steam makes of it. The player's choice decides which of the two is used. One
// that is there in the other way alone is used too, and says so by its PadWay: better than a pad that does nothing.
//
// `in_headset`: the headset's controllers are read there. One of Steam's that does not say what it is may be these, and each press would count twice.
bool IsUsed(size_t which, std::span<const PadSeen> all, PadWay chosen, bool in_headset = false);

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_WHICHPADS_H_
