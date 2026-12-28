#include "app/pads/soundPlaces.h"

namespace KytyLink {

// The sound servers give SDL a name for a device and nothing that leads back to the USB port. So here a DualSense plays sound only while it is the one
// on a cable.
BoxId SystemBoxOfPad(const char* /*path*/) {
	return {};
}

void SystemBoxesOfDevices(std::span<SoundDevice> /*devices*/) {}

} // namespace KytyLink
