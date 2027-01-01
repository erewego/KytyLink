#ifndef KYTYLINK_APP_UI_EVENTS_H_
#define KYTYLINK_APP_UI_EVENTS_H_

#include <cstdint>

// What the pages take, whatever it came from: sdlEvents.h makes it for a window, ray.h for a headset.
namespace KytyLink {

constexpr uint64_t OPTIONS_HOLD_US = 1'000'000; // so long Options is held to recentre: as the emulator has it in a title


inline constexpr char DELETE_KEY = '\x7f'; // as a PageEvent's `character`

enum class By : uint8_t { Keys, Pad, Pointer };

// How its buttons are named.
enum class PadLook : uint8_t { Xbox, PlayStation, Nintendo, Steam };

// How the panel is opened over a title's picture, with what the player has in their hands.
struct PanelWay {
	enum class By : uint8_t {
		Key,       // Escape
		Shoulders, // both, and then Share
		Grips,     // both, and then Menu
		Sticks     // both grips, and then both sticks: their Menu button does not arrive
	};

	By      by  = By::Key;
	PadLook pad = PadLook::Xbox; // with Shoulders

	bool operator==(const PanelWay&) const = default;
};

enum class Direction : uint8_t { Left, Right, Up, Down };

struct PageEvent {
	enum class Kind : uint8_t {
		Move,         // `direction` is held (`down`) or let go; held, it repeats
		Press,        // what has the focus
		Back,
		Tab,          // to the next page (`down`) or the one before
		Scroll,       // by `y` heights of the page, down is positive
		ScrollSpeed,  // `y` heights in a second, until the next one of these
		Point,        // the pointer is at x, y
		PointerPress, // at x, y
		PointerGone,  // it points past the page
		Digit,        // `character`
		Text,         // `character`; '\b' erases one, and so does DELETE_KEY, which also unpairs
		LetGo,        // nothing is held any more: the window lost the keyboard, or a pad went
	};

	Kind      kind      = Kind::LetGo;
	By        by        = By::Keys;
	PadLook   pad       = PadLook::Xbox; // with By::Pad
	Direction direction = Direction::Down;
	bool      down      = false;
	bool      dot       = false; // the pages draw the pointer: a mouse has none of its own in a headset, and a controller has one at the end of its beam
	char      character = 0;
	float     x         = 0; // 0 to 1, from the page's left
	float     y         = 0; // and from its top
};

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_EVENTS_H_
