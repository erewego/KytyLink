#ifndef KYTYLINK_APP_UI_ELEMENT_H_
#define KYTYLINK_APP_UI_ELEMENT_H_

#include "app/ui/texts.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace KytyLink {

struct Rect {
	float x = 0;
	float y = 0;
	float w = 0;
	float h = 0;

	[[nodiscard]] float Right() const { return x + w; }
	[[nodiscard]] float Bottom() const { return y + h; }
	[[nodiscard]] float CentreX() const { return x + w / 2; }
	[[nodiscard]] float CentreY() const { return y + h / 2; }
	[[nodiscard]] bool  Holds(float px, float py) const { return px >= x && px < Right() && py >= y && py < Bottom(); }
	[[nodiscard]] Rect  Inside(float by) const { return {x + by, y + by, w - 2 * by, h - 2 * by}; }
};

enum class Look : uint8_t { Label, Note, Name, Head, Tab, Card, Tile, Row, Arrow, Button, Key, Cell, Panel, Shade, Spinner, Picture, Dot, Figure, Mark, Cross, System,
	TitleCard, // behind a question about a title: its picture above, which goes over into the card
	Logo,      // the title's, on that; its name as long as there is none
	Choice,    // a button there: `note` stands in it, below the text
	PanelWay,  // the buttons that open the panel over a title
};

// What pressing it does.
enum class Act : uint8_t {
	None,
	GoTo,        // `which`: the page
	PickBox,     // `id`
	TypeAddress,
	Type,        // `which`: the character
	Enter,       // what was typed
	Leave,       // as Back
	PickTitle,   // `id`
	PickRunning, // the title that runs: to see it or to close it
	Continue,    // to its picture
	Change,      // `which`: the setting; to its next value
	ChangeBack,
	AskUnpair,   // `id`
	AskDisconnect,
	MakeReport,
	AddToSteam,
	Update,
	Quit,
	ToPages,
	Answer,      // `which`: the button of the question
};

// A piece of a page. The layout makes them anew for each frame, the focus and the pointer look for them, and the drawing goes through them once.
struct Element {
	Look        look = Look::Label;
	Rect        rect;
	std::string text;
	std::string note;             // small, beside or below it
	std::string value;            // on its right
	std::string id;               // of the system or the title
	Act         act     = Act::None;
	int         which   = 0;
	bool        enabled = true;   // false: grey; it can have the focus and does nothing
	bool        marked  = false;  // the page that is open, the system that is connected, a cell that waits for its digit
	bool        warns   = false;  // in amber
	bool        faint   = false;  // in grey, though it can be pressed: a system that was not found
	bool        centred = false;
	bool        scrolls = false;
	bool        top     = false;  // of the layer in front: a question, when there is one
	bool        header  = false;  // above the pages and the same on each of them: the tabs, and the system that is connected
	bool        unpairs = false;  // the button that erases elsewhere, and the key "Delete", ask whether to unpair it
	bool        by_pointer = false; // only a pointer needs it; `key` is that of the element it belongs to
	int8_t      steps   = 0;      // not 0: it is a slider with so many to each side,
	int8_t      step    = 0;      // and stands here
	uint8_t     start   = 0;      // the highest has the focus when the page opens; what is not enabled comes last
	Text        verb    = Text::Select; // what the help says that pressing it does
	uint64_t    key     = 0;      // the same from frame to frame; 0: takes no focus
};

// The key of what does that; never 0.
uint64_t KeyOf(Act act, int which = 0, std::string_view id = {});

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_ELEMENT_H_
