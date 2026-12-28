#ifndef KYTYLINK_APP_UI_TEXTS_H_
#define KYTYLINK_APP_UI_TEXTS_H_

#include <cstdint>
#include <span>

// Every word on the pages. A row or a button has a word or two, never a sentence.
namespace KytyLink {

enum class Text : uint8_t {
	None,
	// Tabs
	Systems, Library, Settings,
	// Systems
	New, Ready, Connected, Busy, Away, NotPaired, Today, Yesterday, DaysAgo, NoSystems, Searching, Address,
	// Code
	CodeOnTv, Checking, WrongCode, TooManyTries, Ok, Erase,
	// Library
	NoTitles, WatchOnly, Vr, Running, Starting, Loading, Closing, Continue, Close,
	// Settings
	Controllers, Direct, SteamInput, AsXboxPad, PictureSize, Automatic, Now, Sound, SoundHere, SoundTv, SoundBoth, Quit,
	// Questions
	CloseGame, SaveFirst, UnpairThis, BackToGame, CloseAndStart, HowToPlay, InVr, OnScreen, NoAnswer, EndGame, Wait, Connecting, Cancel, Back, Unpair,
	// Problems
	NotFound, SystemChanged, NotPairedNow, NoMemory, ConnectionLost, NotStarted, GameEnded, Again, PairAgain, SmallerPicture,
	// Panel
	Good, Weak, Lost, Picture, Asked, Frames, Delay, Network, LostData,
	// Help
	Select, Connect, Pair, Start, Change, Tabs,
	// Keys
	KeyEnter, KeyEscape, KeyTab, KeyDelete,
	Count
};

const char* Say(Text text);

// Another language: Text::Count texts in the order above that stay where they are; a null one, or no list, is said in English.
void SetTexts(std::span<const char* const> texts);

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_TEXTS_H_
