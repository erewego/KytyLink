#ifndef KYTYLINK_APP_PADS_MOTORS_H_
#define KYTYLINK_APP_PADS_MOTORS_H_

#include "protocol/pads.h"

#include <cstdint>

namespace KytyLink {

struct Motors {
	uint16_t low  = 0; // the heavy one, 65535: all it can
	uint16_t high = 0; // the light one

	bool operator==(const Motors&) const = default;
};

// What a pad with two motors does for what the title wants. `haptics`: it plays no waveform, so the strength and the frequency that came for each side
// become motors too. Such motors cannot choose their frequency: the heavy one gets what is low and the light one what is high, whichever side it is on.
Motors MotorsFor(const PadEffects& effects, bool haptics);

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_MOTORS_H_
