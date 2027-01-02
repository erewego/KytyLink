// What Bitrate is at first in a package for a headset. Built once for each with what its build script says (app/window/part.cmake).
#include "app/ui/sizes.h"
#include "app/window/settingsFile.h"
#include "tests/pads-check.h"

using namespace KytyLink;

int main() {
	CHECK(Settings().most_mbit == 400); // README, Network: what was measured over a headset's Wi-Fi
	CHECK(SettingsFile::Read("").most_mbit == 400 && SettingsFile::Read("hdr 1\n").most_mbit == 400);
	// Only what the player has chosen is written: what the package begins with may be another one day. Chosen is chosen, also when it is Automatic or that same 400.
	const auto text = [](const Settings& s) { return SettingsFile::Text(s); };
	CHECK(text({}).find("mbit") == std::string::npos && text({.eyes = false}).find("mbit") == std::string::npos);
	for (const uint32_t mbit: BITRATES) {
		const Settings again = SettingsFile::Read(text({.most_mbit = mbit, .mbit_chosen = true}));
		CHECK(again.most_mbit == mbit && again.mbit_chosen && text(again) == text({.most_mbit = mbit, .mbit_chosen = true}));
	}
	CHECK(text({.most_mbit = 400, .mbit_chosen = true}).find("mbit 400\n") != std::string::npos);
	CHECK(text({.tv = TvPicture::Off}) == text({})); // (the system's setting, and not this device's)
	return Result();
}
