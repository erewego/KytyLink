#include "app/ui/texts.h"

#include <array>
#include <cstddef>

namespace KytyLink {

namespace {
constexpr size_t COUNT = static_cast<size_t>(Text::Count);

struct Entry {
	Text        text;
	const char* english;
};

constexpr std::array<Entry, COUNT> ENGLISH = {{
	{Text::None, ""},
	{Text::Systems, "Systems"},
	{Text::Library, "Library"},
	{Text::Settings, "Settings"},
	{Text::New, "New"},
	{Text::Ready, "Ready"},
	{Text::Connected, "Connected"},
	{Text::Busy, "Busy"},
	{Text::Away, "Not found"},
	{Text::NotPaired, "Not paired"},
	{Text::Today, "Today"},
	{Text::Yesterday, "Yesterday"},
	{Text::DaysAgo, "days ago"}, // after a number from 2 on
	{Text::NoSystems, "No systems"},
	{Text::Searching, "Searching"},
	{Text::Address, "Address"},
	{Text::OffPerhaps, "KytyLink off?"}, // under "Not found": it may be switched off there
	{Text::Disconnect, "Disconnect"},
	{Text::CodeOnTv, "TV code"},
	{Text::Checking, "Checking"},
	{Text::WrongCode, "Wrong code"},
	{Text::WaitAMinute, "Wait a minute"}, // it goes on by itself
	{Text::TooManyTries, "Locked"},
	{Text::Ok, "OK"},
	{Text::Erase, "Erase"},
	{Text::NoTitles, "No titles"},
	{Text::WatchOnly, "Watch only"},
	{Text::TvOnly, "TV only"},
	{Text::Vr, "VR"},
	{Text::FilesAway, "Missing"}, // on a title
	{Text::DesktopMode, "Desktop mode"}, // on the system's own screen: that shows its desktop now, and no games
	{Text::Running, "Running"},
	{Text::Starting, "Starting"},
	{Text::Loading, "Loading"},
	{Text::Closing, "Closing"},
	{Text::Continue, "Continue"},
	{Text::Close, "Close"},
	{Text::Controllers, "Controllers"},
	{Text::Direct, "Direct"},
	{Text::SteamInput, "Steam Input"},
	{Text::AsXboxPad, "Xbox pad"},
	{Text::NoAccess, "No access"}, // to a Steam Controller
	{Text::SteamToo, "Steam runs"},
	{Text::SwapButtons, "Swap A/B, X/Y"},
	{Text::PadsBehind, "Pads in background"},
	{Text::PictureSize, "Picture size"},
	{Text::Automatic, "Automatic"},
	{Text::Now, "Now"},
	{Text::Hdr, "HDR"},
	{Text::Sdr, "SDR"}, // of the picture that comes, when the screen has HDR
	{Text::SdrHeadset, "SDR headset"},
	{Text::HdrRefused, "Headset refuses"},
	{Text::FullColour, "Full colour"},
	{Text::FrameRate, "Frame rate"},
	{Text::FramePacing, "Frame pacing"},
	{Text::Even, "Even"},
	{Text::SlowScreen, "slow screen"}, // it stands behind the name of what the screen has too few refreshes for
	{Text::NoTimes, "No times"}, // the system does not say when its pictures are due
	{Text::Comparing, "Comparing"}, // off and on in turn
	{Text::Bitrate, "Bitrate"},
	{Text::Brightness, "Brightness"},
	{Text::ToneMapping, "Tone mapping"},
	{Text::Natural, "Natural"},
	{Text::Highlights, "Highlights"},
	{Text::Contrast, "Contrast"},
	{Text::Sound, "Sound"},
	{Text::SoundHere, "Here"},
	{Text::SoundTv, "TV"},
	{Text::SoundBoth, "Both"},
	{Text::EyeTracking, "Eye tracking"},
	{Text::TvPicture, "TV picture"}, // while a title is seen in the headset
	{Text::OneEye, "One eye"},
	{Text::BothEyes, "Both eyes"},
	{Text::OlderSystem, "Older system"}, // it does not know that setting
	{Text::On, "On"},
	{Text::Off, "Off"},
	{Text::Report, "Report"},
	{Text::Make, "Make"},
	{Text::Quit, "Quit"},
	{Text::AddToSteam, "Add to Steam"},
	{Text::UpdateInSteam, "Update in Steam"},
	{Text::InSteam, "In Steam"},
	{Text::NoSteam, "No Steam"},
	{Text::CloseSteam, "Close Steam"},
	{Text::SteamAsked, "Steam asked"},
	{Text::OutsideSteam, "Outside Steam"},
	{Text::NoControllers, "No controllers"},
	{Text::NotWritten, "Not written"},
	{Text::FullScreen, "Full screen"},
	{Text::MuteBehind, "Mute in background"},
	{Text::ConnectionWarning, "Connection warning"},
	{Text::UpdateCheck, "Update check"}, // (PRIVACY.md names it)
	{Text::Update, "Update"},
	{Text::Downloading, "Downloading"}, // and how much of it
	{Text::Installing, "Installing"},
	{Text::Restart, "Restart"}, // the app
	{Text::DisconnectFirst, "Disconnect first"}, // from the title
	{Text::WrongFile, "Wrong file"},
	{Text::DiskFull, "Disk full"},
	{Text::NotWritable, "Not writable"},
	{Text::NotInstalled, "Not installed"},
	{Text::Trackpads, "Trackpads"},
	{Text::Split, "Split"},
	{Text::Single, "Single"},
	{Text::GyroAim, "Gyro aim"},
	{Text::Yaw, "Yaw"},
	{Text::PlayerSpace, "Player space"},
	{Text::Roll, "Roll"},
	{Text::GyroUpright, "Held upright"},
	{Text::GyroGravity, "By gravity"},
	{Text::GyroWheel, "Steering wheel"},
	{Text::GyroHand, "Gyro hand"}, // of a headset's two controllers
	{Text::Right, "Right"},
	{Text::Left, "Left"},
	{Text::ClickFeedback, "Click feedback"},
	{Text::CloseGame, "Close game"},
	{Text::QuitThis, "Quit?"},
	{Text::Switch, "Switch"}, // another one starts,
	{Text::Closes, "Closes"}, // and this one, whose name comes behind it, is closed for that
	{Text::SaveFirst, "Save first"},
	{Text::UnpairThis, "Unpair?"},
	{Text::Play, "Play"},
	{Text::InVr, "Play in VR"},
	{Text::OnScreen, "Play on screen"},
	{Text::NoAnswer, "No answer"},
	{Text::EndGame, "End game"},
	{Text::Wait, "Wait"},
	{Text::Connecting, "Connecting"},
	{Text::Cancel, "Cancel"},
	{Text::Back, "Back"},
	{Text::Unpair, "Unpair"},
	{Text::PlayerOne, "Player 1"}, // to play as that one
	{Text::PlayerTwo, "Player 2"},
	{Text::Watch, "Watch"},
	{Text::Taken, "Taken"}, // player 2's place is
	{Text::VrGame, "VR game"}, // there is no player 2 and nothing to watch
	{Text::Player, "Player"}, // with the number behind it: who the player here is now
	{Text::Watching, "Watching"},
	{Text::RunningInVr, "Running in VR"},
	{Text::NotFound, "Not found"},
	{Text::SystemChanged, "System changed"},
	{Text::NoMemory, "No memory"},
	{Text::ConnectionLost, "Connection lost"},
	{Text::NotStarted, "Not started"},
	{Text::GameEnded, "Game ended"},
	{Text::Crashed, "KytyLink crashed"},
	{Text::GameCrashed, "Game crashed"},
	{Text::GameClosed, "Game closed"},
	{Text::GameStopped, "Game stopped"},
	{Text::NotClosed, "Not closed"},
	{Text::Again, "Try again"},
	{Text::PairAgain, "Pair again"},
	{Text::SmallerPicture, "Smaller picture"},
	{Text::Good, "Good"},
	{Text::Weak, "Weak"},
	{Text::Lost, "No connection"},
	{Text::Picture, "Picture"},
	{Text::Asked, "Asked"},
	{Text::Frames, "Frames"},
	{Text::Delay, "Delay"},
	{Text::Network, "Network"},
	{Text::LostData, "Lost"},
	{Text::WeakNetwork, "Weak network"},
	{Text::NoPicture, "No picture"},
	{Text::PanelIs, "KytyLink menu"}, // what the buttons before it open
	{Text::Grips, "Grips"}, // of a headset's controllers, both
	{Text::Share, "Share"}, // on a PlayStation's pad; the others have a sign there
	{Text::InTheHeadset, "In the headset"},
	{Text::Select, "Select"},
	{Text::Connect, "Connect"},
	{Text::Pair, "Pair"},
	{Text::Start, "Start"},
	{Text::Change, "Change"},
	{Text::Tabs, "Tabs"},
	{Text::KeyEnter, "Enter"},
	{Text::KeyEscape, "Esc"},
	{Text::KeyTab, "Tab"},
	{Text::KeyDelete, "Del"},
}};

constexpr bool InOrder() {
	for (size_t i = 0; i < COUNT; i++) {
		if (ENGLISH[i].text != static_cast<Text>(i) || ENGLISH[i].english == nullptr) {
			return false;
		}
	}
	return true;
}
static_assert(InOrder());

std::span<const char* const> g_texts;
} // namespace

const char* Say(Text text) {
	const auto i = static_cast<size_t>(text);
	if (i >= COUNT) {
		return "";
	}
	return i < g_texts.size() && g_texts[i] != nullptr ? g_texts[i] : ENGLISH[i].english;
}

void SetTexts(std::span<const char* const> texts) {
	g_texts = texts;
}

} // namespace KytyLink
