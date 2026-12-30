#ifndef KYTYLINK_APP_WINDOW_WINDOWPLACE_H_
#define KYTYLINK_APP_WINDOW_WINDOWPLACE_H_

#include <string>

namespace KytyLink {

// What is known of the place where the window is shown.
struct WindowPlace {
	std::string edition;           // ThisSystem::Edition
	std::string desktop;           // that the system says the app runs in
	std::string display;           // the X server that it is on; empty: none
	bool        nested    = false; // a whole desktop within something else says that it is there
	bool        gamescope = false; // it says so of itself

	static WindowPlace Here();

	[[nodiscard]] bool IsHeadset() const; // it has no screen but its own
	// Such a desktop can itself be a window of gamescope, and hands on what that one says of itself: so it is asked first.
	[[nodiscard]] bool IsDesktop() const;
	// gamescope shows the window by itself on a screen, as in Steam's Gaming Mode: one title at a time, and nothing beside it. A headset's shows it as a picture in the room, which is good as it is.
	[[nodiscard]] bool IsForOneTitle() const { return gamescope && !IsDesktop() && !IsHeadset(); }
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_WINDOWPLACE_H_
