#include "app/pads/whichPads.h"

#include <algorithm>

namespace KytyLink {

namespace {

bool SaysWhatItIs(const PadSeen& pad) {
	return pad.maker != VALVE || pad.product != STEAM_VIRTUAL_PAD;
}

} // namespace

bool IsUsed(size_t which, std::span<const PadSeen> all, PadWay chosen, bool in_headset) {
	const PadSeen& pad = all[which];
	if (in_headset && !SaysWhatItIs(pad)) {
		return false;
	}
	return pad.way == chosen || std::none_of(all.begin(), all.end(), [&](const PadSeen& other) {
		// One of Steam's that does not say what it is may be any of them.
		return other.way == chosen && !(in_headset && !SaysWhatItIs(other)) && (!SaysWhatItIs(pad) || !SaysWhatItIs(other) || (other.maker == pad.maker && other.product == pad.product));
	});
}

} // namespace KytyLink
