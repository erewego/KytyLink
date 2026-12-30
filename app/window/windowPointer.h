#ifndef KYTYLINK_APP_WINDOW_WINDOWPOINTER_H_
#define KYTYLINK_APP_WINDOW_WINDOWPOINTER_H_

#include <array>
#include <string>
#include <string_view>

struct SDL_Cursor;
struct SDL_Surface;
struct SDL_Window;
union SDL_Event;

namespace KytyLink {

// The pointer in the app's window. It is the system's arrow, but where a headset shows the window by itself: there it is the end of a laser, and a round dot, as at the end of the beam in the app's own VR
// pages. It is the system that moves it: nothing of the pages is drawn for it.
class WindowPointer {
public:
	// What is known of the place where the window is shown.
	struct Place {
		std::string edition;           // ThisSystem::Edition
		std::string desktop;           // that the system says the app runs in
		bool        nested    = false; // a whole desktop within something else says that it is there
		bool        gamescope = false; // it says so of itself
	};
	static Place Here();

	struct Look {
		bool        dot = false;
		const char* why = ""; // for the report; empty: there is nothing to be said, as on any PC
	};
	// The dot only where all of it says that a laser points. `wish`: KYTYLINK_POINTER, which is "dot" or "arrow" for trying it out.
	static Look Choose(const Place& place, std::string_view wish);

	// So many pixels wide and high, with the hot spot in the middle (SDL_PROP_SURFACE_HOTSPOT_X_NUMBER). The dot is as large a part of it on every screen, because gamescope makes every pointer as wide as any other in a headset. Null: SDL says why.
	static SDL_Surface* Picture(int size, bool pressed);
	static int          SizeFor(float scale); // of the window

	WindowPointer() = default;
	~WindowPointer() { End(); }
	WindowPointer(const WindowPointer&)            = delete;
	WindowPointer& operator=(const WindowPointer&) = delete;

	void Begin(bool dot) { m_dot = dot; }
	void End(); // before SDL ends
	void Take(const SDL_Event& e);
	// With each refresh. False, once: the dot was wanted and could not be made, SDL says why, and it is the arrow from now on. `window` may be null. `hidden`: a title has the screen.
	bool Follow(SDL_Window* window, bool hidden);

private:
	bool Make(int size);

	std::array<SDL_Cursor*, 2> m_cursors = {}; // let go, and pressed
	int                        m_size    = 0;  // of them; 0: there are none
	bool                       m_dot     = false;
	bool                       m_pressed = false;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_WINDOWPOINTER_H_
