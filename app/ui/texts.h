#ifndef KYTYLINK_APP_UI_TEXTS_H_
#define KYTYLINK_APP_UI_TEXTS_H_

#include <cstdint>
#include <span>

// Every word on the pages. A row or a button has a word or two, never a sentence.
namespace KytyLink {

enum class Text : uint8_t {
	None,
	// Tabs
	Boxes, Library, Settings,
	// Boxes
	New, Paired, Connected, Busy, Away, NoBoxes, Searching, Address,
	// Code
	CodeOnTv, Checking, WrongCode, TooManyTries, Ok, Erase,
	// Library
	NoTitles, WatchOnly, Vr, Running, Starting, Loading, Closing, Continue, Close,
	// Settings
	Controllers, Direct, SteamInput, AsXboxPad, PictureSize, Automatic, Now, Sound, SoundHere, SoundTv, SoundBoth, ForgetBox, NoBox, Quit,
	// Questions
	CloseGame, SaveFirst, ForgetThis, BackToGame, CloseAndStart, HowToPlay, InVr, OnScreen, NoAnswer, EndGame, Wait, Connecting, Cancel, Back, Forget,
	// Problems
	NotFound, BoxChanged, NoMemory, ConnectionLost, NotStarted, GameEnded, Again, PairAgain, SmallerPicture,
	// Panel
	Good, Weak, Lost, Picture, Asked, Frames, Delay, Network, LostData,
	// Help
	Select, Connect, Pair, Start, Change, Tabs,
	// Keys
	KeyEnter, KeyEscape, KeyTab,
	Count
};

const char* Say(Text text);

// Another language: Text::Count texts in the order above that stay where they are; a null one, or no list, is said in English.
void SetTexts(std::span<const char* const> texts);

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_TEXTS_H_
