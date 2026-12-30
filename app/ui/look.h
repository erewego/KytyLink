#ifndef KYTYLINK_APP_UI_LOOK_H_
#define KYTYLINK_APP_UI_LOOK_H_

#include <imgui.h>

// Colours, and sizes in units of which a page has at least 1280 by 720: one pixel on a Steam Deck, 1.5 on a TV of 1920x1080.
namespace KytyLink::Style {

inline constexpr float LEAST_WIDTH  = 1280;
inline constexpr float LEAST_HEIGHT = 720;

inline constexpr ImU32 GROUND      = IM_COL32(13, 15, 21, 255);
inline constexpr ImU32 PANEL       = IM_COL32(22, 25, 33, 255);
inline constexpr ImU32 PANEL_CLEAR = IM_COL32(22, 25, 33, 235); // over a title's picture
inline constexpr ImU32 RAISED      = IM_COL32(37, 42, 55, 255);
inline constexpr ImU32 RAISED_DIM  = IM_COL32(37, 42, 55, 120); // a button that does nothing now
inline constexpr ImU32 SHADE       = IM_COL32(5, 6, 9, 190);
inline constexpr ImU32 LINE        = IM_COL32(255, 255, 255, 22);
inline constexpr ImU32 FOCUS       = IM_COL32(255, 255, 255, 34);
inline constexpr ImU32 WHITE       = IM_COL32(236, 238, 244, 255);
inline constexpr ImU32 GREY        = IM_COL32(160, 166, 180, 255);
inline constexpr ImU32 DIM         = IM_COL32(110, 114, 126, 255);
inline constexpr ImU32 VALUE       = IM_COL32(170, 205, 255, 255);
inline constexpr ImU32 ACCENT      = IM_COL32(120, 170, 255, 255);
inline constexpr ImU32 AMBER       = IM_COL32(255, 184, 72, 255);
inline constexpr ImU32 ON_ACCENT   = IM_COL32(13, 15, 21, 255);

inline constexpr float TEXT_HEAD   = 32;
inline constexpr float TEXT_NAME   = 26;
inline constexpr float TEXT        = 22;
inline constexpr float TEXT_SMALL  = 18;
inline constexpr float TEXT_WITHIN = 15; // in a button, below what it does: why it is grey

inline constexpr float MARGIN      = 48;
inline constexpr float TOP         = 88; // the tabs
inline constexpr float BOTTOM      = 56; // the line of help
inline constexpr float COLUMN      = 860; // lists: longer lines are hard to follow
inline constexpr float SYSTEM_DOT  = 20; // the middle of its dot, in the button of the system that is connected,
inline constexpr float SYSTEM_NAME = 36; // and where its name begins
inline constexpr float CROSS       = 68; // the end of a card, where a pointer unpairs
inline constexpr float ROUND       = 12;
inline constexpr float FOCUS_LINE  = 3;

// A title: its square picture, and two lines of its name below.
inline constexpr float TILE_PAD    = 6;
inline constexpr float TILE_ROUND  = 8;
inline constexpr float TILE_GAP    = 7; // between picture and name
inline constexpr float TILE_NAME   = 2 * 1.2f * TEXT_SMALL;
inline constexpr float TILE_BELOW  = TILE_GAP + TILE_NAME + 4;
inline constexpr float SCROLL_BAR  = 8;

// Above the others: the title that runs.
inline constexpr float BAND        = 120;

// While a title starts: its name and how far it is, over the help and over its picture, which becomes dark there.
inline constexpr float START_ROOM  = 88;  // for both
inline constexpr float START_NAME  = 38;  // for the first of them, which a logo takes the place of when it lies too low: it stands where the letters stand
inline constexpr float START_FADE  = 128; // so far above them it begins,
inline constexpr float START_DARK  = 44;  // and here, between the name and the smaller text, it is as dark as at the edges
inline constexpr float START_CLEAR = BOTTOM + START_ROOM + (START_FADE - START_DARK) / 2; // from the lower edge of the page to where half of it is dark: a logo is to end above that

// How much of the picture behind the library is seen; the rest is GROUND. So much that every text has 4.5 to 1 against it where the picture is white:
// the tabs and the help are grey, the names white, also under FOCUS. While a title starts its logo has 3 to 1 at least.
inline constexpr float EDGES_SHARE = 0.15f; // the tabs and the help
inline constexpr float NAMES_SHARE = 0.27f;

// A card about a title: its picture above, which goes over into the card downwards. Where the middle of a logo of full height lies, 98 % of what
// is seen is the card: the darkest logo that is taken has 3 to 1 there over a white picture, and a white one 7 to 1 at its upper edge.
inline constexpr float CARD_WIDTH     = 800;
inline constexpr float CARD_HEIGHT    = 596;
inline constexpr float CARD_PAD       = 32;
inline constexpr float CARD_ROUND     = 16;
inline constexpr float CARD_PICTURE   = CARD_WIDTH * 9 / 16;
inline constexpr float CARD_FADE      = 150; // it begins so far down,
inline constexpr float CARD_FADED     = 400; // and is the card from here on
inline constexpr float CARD_NAME      = 438; // the lower edge of the logo or the name,
inline constexpr float LOGO_WIDTH     = 330; // and how large the logo becomes at most
inline constexpr float LOGO_HEIGHT    = 120;

} // namespace KytyLink::Style

#endif // KYTYLINK_APP_UI_LOOK_H_
