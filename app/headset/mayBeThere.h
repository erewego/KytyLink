#ifndef KYTYLINK_APP_HEADSET_MAYBETHERE_H_
#define KYTYLINK_APP_HEADSET_MAYBETHERE_H_

#include <string>
#include <string_view>

namespace KytyLink {

// Whether to look for a headset when nobody has asked for one. Just asking SteamVR starts it, with its windows and all, on the desktop of somebody who only wants
// to play in a window: so it is asked only when it runs already. Other runtimes say by themselves that nothing is there.
bool HeadsetMayBeThere();

// Whether that has to be asked again before the software of a headset that was lost is started once more. Not when the player has asked for the headset: he wants
// it back. Nor on a device that is one: there its software is another app, of which only the loader knows.
constexpr bool AsksAgain(bool wanted, bool only_headset) {
	return !wanted && !only_headset;
}

// What the machine says its runtime is, as OpenXR's loader finds it: the file's name, or what is in it. Empty: there is none.
std::string NamedRuntime();

// `runtime`: the file that names it, or what is in it.
bool IsSteamVr(std::string_view runtime);

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_MAYBETHERE_H_
