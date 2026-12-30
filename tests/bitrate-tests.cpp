// What Bitrate is at first in a package for a headset. Built once for each with what its build script says (app/window/part.cmake).
#include "app/ui/sizes.h"
#include "app/window/settingsFile.h"
#include "tests/pads-check.h"

using namespace KytyLink;

int main() {
	CHECK(Settings().most_mbit == 400); // README, Network: what was measured over a headset's Wi-Fi
	CHECK(SettingsFile::Read("").most_mbit == 400 && SettingsFile::Read("hdr 1\n").most_mbit == 400);
	return Result();
}
