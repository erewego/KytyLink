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
	New, Ready, Connected, Busy, Away, NotPaired, Today, Yesterday, DaysAgo, NoSystems, Searching, Address, OffPerhaps, Disconnect,
	// Code
	CodeOnTv, Checking, WrongCode, WaitAMinute, TooManyTries, Ok, Erase,
	// Library
	NoTitles, WatchOnly, TvOnly, Vr, FilesAway, DesktopMode, Running, Starting, Loading, Closing, Continue, Close,
	// Settings
	Controllers, Direct, SteamInput, AsXboxPad, NoAccess, SteamToo, SwapButtons, PadsBehind, PictureSize, Automatic, Now, Hdr, Sdr, SdrHeadset, HdrRefused, FullColour, FrameRate, FramePacing, Even, SlowScreen, NoTimes, Comparing, Bitrate, Brightness, ToneMapping, Natural, Highlights, Contrast, Sound, SoundHere, SoundTv, SoundBoth, EyeTracking, TvPicture, OneEye, BothEyes, OlderSystem, On, Off, Report, Make, Quit,
	AddToSteam, UpdateInSteam, InSteam, NoSteam, CloseSteam, SteamAsked, OutsideSteam, NoControllers, NotWritten,
	FullScreen, MuteBehind, ConnectionWarning,
	UpdateCheck, Update, Downloading, Installing, Restart, DisconnectFirst, WrongFile, DiskFull, NotWritable, NotInstalled,
	Trackpads, Split, Single, GyroAim, Yaw, PlayerSpace, Roll, GyroUpright, GyroGravity, GyroWheel, GyroHand, Right, Left, ClickFeedback,
	// Questions
	CloseGame, QuitThis, Switch, Closes, SaveFirst, UnpairThis, Play, InVr, OnScreen, NoAnswer, EndGame, Wait, Connecting, Cancel, Back, Unpair, PlayerOne, PlayerTwo, Watch, Taken, VrGame, Player, Watching, RunningInVr,
	// Problems
	NotFound, SystemChanged, NoMemory, ConnectionLost, NotStarted, GameEnded, Crashed, GameCrashed, GameClosed, GameStopped, NotClosed, Again, PairAgain, SmallerPicture,
	// Panel
	Good, Weak, Lost, Picture, Asked, Frames, Delay, Network, LostData,
	// Over the title
	WeakNetwork, NoPicture, PanelIs, Grips, Share,
	// In the window meanwhile
	InTheHeadset,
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
