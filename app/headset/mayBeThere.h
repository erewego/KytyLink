#ifndef KYTYLINK_APP_HEADSET_MAYBETHERE_H_
#define KYTYLINK_APP_HEADSET_MAYBETHERE_H_

#include <string>
#include <string_view>

namespace KytyLink {

// Whether to look for a headset when nobody has asked for one. Just asking SteamVR starts it, with its windows and all, on the desktop of somebody who only wants
// to play in a window: so it is asked only when it runs already. Other runtimes say by themselves that nothing is there.
bool HeadsetMayBeThere();

// What the machine says its runtime is, as OpenXR's loader finds it: the file's name, or what is in it. Empty: there is none.
std::string NamedRuntime();

// `runtime`: the file that names it, or what is in it.
bool IsSteamVr(std::string_view runtime);

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_MAYBETHERE_H_
