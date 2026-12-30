#ifndef KYTYLINK_APP_WINDOW_GAMESCOPEFOCUS_H_
#define KYTYLINK_APP_WINDOW_GAMESCOPEFOCUS_H_

#include <cstdint>
#include <memory>
#include <string>

namespace KytyLink {

// Whom pads, keys and pointer are meant for.
enum class InputOf : uint8_t {
	App,   // or nobody knows better
	Steam, // its menu lies over the window, or it is in front itself
	Other  // another program is in front
};

// What gamescope says on the root window of its first X server, for Steam. The app is usually on another one of its servers. There the window keeps the keyboard, by X, while Steam's menu lies over
// it: so SDL does not hear of the menu.
struct GamescopeSays {
	uint32_t    input_app = 0; // GAMESCOPE_FOCUSED_APP: gets keys and pointer; 0: one without a number
	uint32_t    shown_app = 0; // GAMESCOPE_FOCUSED_APP_GFX: whose picture is shown; 0: none, or not said
	uint32_t    window    = 0; // GAMESCOPE_FOCUSED_WINDOW: the one that is shown,
	std::string display;       // GAMESCOPE_FOCUS_DISPLAY: and the server that it is on
};

class GamescopeRoot {
public:
	virtual ~GamescopeRoot() = default;
	// In each refresh: it asks the server only when something was written, and does not wait for it. False: it is gone.
	virtual bool Read(GamescopeSays& says) = 0;
};
// `display`: the app's own server. Null: there is none that can be asked.
std::unique_ptr<GamescopeRoot> FindGamescopeRoot(const std::string& display);

class GamescopeFocus {
public:
	void Begin(std::unique_ptr<GamescopeRoot> root, const std::string& display);
	void End() { *this = {}; }
	// `window`: the app's, by X.
	InputOf Look(uint32_t window);

	[[nodiscard]] bool Knows() const { return m_known; }

private:
	std::unique_ptr<GamescopeRoot> m_root;
	GamescopeSays                  m_says;
	std::string                    m_display;
	bool                           m_known = false; // it has said that the app's window is the one that is shown: so it is this gamescope, and what it says is about the app
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_GAMESCOPEFOCUS_H_
