#include "app/pads/whichPads.h"

#include <algorithm>

namespace KytyLink {

namespace {

bool SaysWhatItIs(const PadSeen& pad) {
	return pad.maker != VALVE || pad.product != STEAM_VIRTUAL_PAD;
}

} // namespace

bool IsUsed(size_t which, std::span<const PadSeen> all, PadWay chosen, Nameless nameless) {
	const PadSeen& pad = all[which];
	if (nameless != Nameless::Full && !SaysWhatItIs(pad)) {
		return nameless == Nameless::Alone && std::none_of(all.begin(), all.end(), SaysWhatItIs);
	}
	return pad.way == chosen || std::none_of(all.begin(), all.end(), [&](const PadSeen& other) {
		if (other.way != chosen || (nameless != Nameless::Full && !SaysWhatItIs(other))) {
			return false;
		}
		// One of Steam's that does not say what it is may be any of them.
		return !SaysWhatItIs(pad) || !SaysWhatItIs(other) || (other.maker == pad.maker && other.product == pad.product);
	});
}

} // namespace KytyLink
