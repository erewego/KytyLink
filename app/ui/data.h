#ifndef KYTYLINK_APP_UI_DATA_H_
#define KYTYLINK_APP_UI_DATA_H_

#include "app/ui/events.h"
#include "protocol/pose.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// What the pages show and what they ask for. The app fills it from the service, the tests with made-up data. All of it in the thread that draws.
namespace KytyLink {

// A machine that Kyty runs on: paired with this device, or found in the network.
struct SystemInfo {
	std::string id; // stays when its name or address changes
	std::string name;
	bool        paired = false;
	// False: known from before, not found now; if paired, it is tried at its last address. One that was found stays so for some seconds after it was
	// last heard of: a lost packet must not move the list under the player's hand.
	bool        here   = true;
	std::string used_by;       // the other device that is connected to it; empty: free
	// It has unpaired this device, or has another key than the one that was paired: Problem::Unpaired and OtherKey. `paired` stays, because anybody could
	// say so in its place: until the two are paired again, or it is unpaired here as well.
	bool        unpaired_there = false;
	int         last_seen_days = -1; // so many midnights ago; 0: today, below that: not known
	std::string address {};          // where it is, or was last; it is shown when another one has the same name. Empty: not known
};

enum class LinkStep : uint8_t { None, Connecting, Connected };

// Checking: from SendCode on. None after that: the code was right, and the new pairing has taken the place of the old one, if there was any. When something
// else has ended it (Problem), it stays Checking until AskForCode or StopPairing.
// Wait: the system shows no code yet, and will by itself after a while. TooManyTries: the same after a longer one,
// because this device is locked. AppState::wait_s says how long.
enum class PairingStep : uint8_t { None, Checking, WrongCode, Wait, TooManyTries };

// OtherKey: the system there is not the one that was paired, or was set up anew. Busy: another device is connected to it, or too many want to be.
// Unpaired: it has just said `unpaired_there`, as the end of the connection, or did not let this device in. With both of them `unpaired_there` is set.
// Crashed: this app, the last time. OutsideSteam: Steam has not started this app, and only then do the headset's controllers reach it.
// Ended (it is not known how, or memory ran out), TitleCrashed, TitleClosed (from another device), TitleStopped (somebody ended it from outside), NotStarted, NotClosed: about the title that
// AppState::problem_title names. TvOnly: the same, of one that was started here and runs, but cannot be seen from here. One that the player has ended himself, with this app or in the title, is no problem.
//
// The others are about AppState::system. While that is connected, they are about the one that AskForCode has named, or that was sought.
enum class Problem : uint8_t { None, NotFound, OtherKey, Busy, NoMemory, Lost, NotStarted, Ended, Unpaired, Crashed, TitleCrashed, TitleClosed, TitleStopped, NotClosed, TvOnly, OutsideSteam };

struct TitleInfo {
	std::string id;
	std::string name;
	uint64_t    last_played = 0; // greater is later; 0: never
	bool        vr          = false; // can also be played in a headset
	bool        away        = false; // its files are not there now, so it cannot be started
	bool        screen      = false; // it is no title but the system's whole screen: the first in the list, and nothing is lost when it is closed. `away`: the system does not show that now
};

enum class TitleStep : uint8_t { None, Starting, Loading, Running, Closing, NoAnswer };

// Whether the title that runs can be played as player 2 from here. None: the system does not know that, and it is not offered.
enum class SecondPlace : uint8_t { None, Free, Taken, VrGame };

enum class Controllers : uint8_t { Direct, SteamInput };
// By what a title turns to the left and right, with a Steam Deck's own gyro (app/pads/gyroAim.h). The file has the numbers: only add at the end.
enum class GyroAim : uint8_t {
	Yaw,    // the Deck turned to its left and right, as if it stood upright
	Player, // turned to the left and right in the room, by gravity
	Roll,   // tilted like a steering wheel: what its sensor says
	Count,
};

// Of a headset's two controllers, which are one pad for a flat title: the one whose turning is the pad's gyro. The file has the numbers.
enum class GyroHand : uint8_t { Right, Left };

enum class SoundAt : uint8_t { Here, Tv, Both };

struct PictureSize {
	uint32_t width  = 0; // 0: automatic
	uint32_t height = 0;

	bool operator==(const PictureSize&) const = default;
};

// How an HDR title becomes SDR for this screen.
enum class ToneStyle : uint8_t { Natural, Highlights, Contrast, Count };

// When the title's pictures go to the screen. Off: as they come. Automatic: those that are here early wait for their time, as far as that costs next to no delay. Even: it may cost some.
enum class FramePacing : uint8_t { Off, Automatic, Even };

// Where the player has put the emulator's performance figures with the other hand, at a controller and on a sleeve. None: where they are at first. Of each the point that stays where it is, however large they are, as the
// left grip sees it; at the right hand it is the mirror image.
struct FigurePlaces {
	std::optional<Pose> hand   = {};
	std::optional<Pose> sleeve = {};

	static constexpr float REACH_M = 0.4f; // they are no farther from the hand than that

	bool operator==(const FigurePlaces&) const = default;
};

// What the TV shows while a title is seen with two eyes.
enum class TvPicture : uint8_t { OneEye, BothEyes, Off, Count };

struct Settings {
	Controllers controllers = Controllers::Direct;
	bool        swaps_buttons = false; // A and B, and X and Y, have each other's place: for the title, and on the pages, which press by what is Cross for the title
	bool        pads_behind = false; // they are the title's also while the window is not in front; keyboard and mouse never are. Not in a headset
	bool        one_trackpad = false; // of two the left one is a title's whole touchpad and the right one nothing. False: each is half of it
	GyroAim     gyro         = GyroAim::Yaw; // of a Steam Deck
	GyroHand    gyro_hand    = GyroHand::Right; // only in a headset
	uint32_t    click        = 100;   // how strongly a trackpad clicks that does not by itself (CLICKS in sizes.h)
	PictureSize picture;
	bool        fullscreen = false; // how the window opens. Not in a headset
	bool        fullscreen_chosen = false; // the player has: else it is as it suits the place (AppWindow::OpensWhole)
	uint32_t    fullscreen_presses = 0; // so often has the player set that. The window follows each time, also when it is what was set before. Not kept
	SoundAt     sound = SoundAt::Here;
	bool        mute_behind = false; // the title is silent here while the window is not in front. Not in a headset
	bool        warns = true; // of a weak network, over the title's picture. Not in a headset
	bool        eyes  = true; // the title may know where the player looks
	TvPicture   tv    = TvPicture::OneEye; // the connected system's, and not kept here
	bool        hdr   = true; // when the title and the screen have it. False: never
	bool        full_colour = true; // 4:4:4 for a flat title, when the host can and the network carries it. False: 4:2:0
	uint32_t    frame_rate = 0; // of the title at most, frames a second; 0: as many as the screen shows. In a headset only the headset's own counts
	uint32_t    most_mbit  = KYTYLINK_USUAL_MBIT; // that the pictures may take of the network; 0: as much as they need. The package says what it is at first (CMakeLists.txt)
	bool        mbit_chosen = false; // by the player, and is kept. Else a later package may begin with another one
	int         brightness = 0; // of SDR that is made of an HDR title: steps from -BRIGHTNESS_STEPS to BRIGHTNESS_STEPS (sizes.h), more is brighter
	int         vr_brightness = 0; // the same of a VR title in a headset. One row shows the one that counts now (AppState::Brightness)
	ToneStyle   tone       = ToneStyle::Natural;
	FramePacing pacing     = FramePacing::Even; // of a flat title in a window
	bool        pacing_chosen = false; // as mbit_chosen
	FigurePlaces figures = {}; // no row has them
	bool        looks_for_updates = true; // once a day, whether there is a newer KytyLink. False: this app never asks the internet for anything
};

enum class Quality : uint8_t { Good, Weak, Lost };

// Why that is not Good, for the report: the first of these that is so, and `number` of `of`.
struct Weakness {
	// Silent: nothing came. Lost: of the data. Holes: pictures that had some to be seen, or that had any when most did. Coarse: the bytes that a picture had, of what its size asks for. LeftOut: pictures that the host did not send, because the
	// network was busy. Late: pictures that were, on the way (Evenness; not in Figures).
	enum class Why : uint8_t { None, Silent, Lost, Holes, Coarse, LeftOut, Late, Count };
	Why      why    = Why::None;
	uint32_t number = 0;
	uint32_t of     = 0;
};

struct Figures {
	Quality     quality = Quality::Good;
	PictureSize asked;
	PictureSize shown;
	uint32_t    frames_per_second = 0;
	uint32_t    delay_ms          = 0;
	uint32_t    mbit_per_second   = 0;
	uint32_t    lost_per_mille    = 0;
	uint32_t    second            = 0;     // of the connection that they are of; 0: there was none yet
	bool        hdr               = false; // the title's picture is, and is shown so. In a headset: it is shown in HDR
	bool        hdr_refused       = false; // the headset offered it, and then did not take it
	bool        full_colour       = false; // it comes in 4:4:4
	Weakness    weakness          = {};    // None: `quality` is Good
	bool        says_due          = true;  // false: the host does not say when its pictures are due, though it was asked
	bool        even_fits         = true;  // false: this screen has too few refreshes for each of its pictures, and Even is not to be had
};

enum class Show : uint8_t {
	Pages,
	Nothing, // the title's picture alone; what must be said (Pages::Alone) is shown all the same
	Panel,   // the state of the connection over it
};

// This app in the player's Steam library. Moved: it is there, but starts another copy of it.
enum class SteamEntry : uint8_t { NotHere /* no such library on this system: no row */, NoSteam, Missing, Moved, There };
// After a press. CloseFirst: done by itself as soon as Steam has ended. Asked: Steam runs and was asked to do it.
enum class SteamStep : uint8_t { None, CloseFirst, Asked, Failed };

// What is in the way of a Steam Controller. NoRight: the system does not let this user open it. SteamToo: one is used directly while Steam runs, which has not started this app. Whether Steam does anything with it nobody can tell from here.
enum class PadTrouble : uint8_t { None, NoRight, SteamToo };

// A newer KytyLink (app/update). NotHere: this build or this system cannot look for one, and nothing of it is seen, its setting neither.
enum class UpdateStep : uint8_t {
	NotHere,
	None,
	Offered,     // `version`
	Downloading, // `percent`
	Installing,
	Ready,       // it is in its place, and counts from the next start
	Failed
};
enum class UpdateFault : uint8_t { None, NoConnection, NotThere, WrongFile, DiskFull, NotWritable, Busy /* another copy of the app is at it */, NotInstalled };

struct UpdateState {
	UpdateStep  step  = UpdateStep::NotHere;
	UpdateFault fault = UpdateFault::None; // with Failed
	int         percent = 0;
	std::string version;          // the newer one's, as "0.2.0"
	bool        installs = false; // this app can put it in its own place. False: it only says so
	bool        may      = true;  // no title is played or connected, and none is on its way. Else nothing is put anywhere, and nothing starts again

	bool operator==(const UpdateState&) const = default;
};

struct AppState {
	Show                   show    = Show::Pages;
	std::optional<FramePacing> pacing_said     = {};    // at the start, and it counts in place of the setting
	bool                       pacing_compares = false; // or both ways in turn, to compare them
	bool                   headset      = false; // the pages are a plane in one
	bool                   follows_eyes = false; // and it can tell where the player looks
	bool                   tv_row       = false; // a title for the headset runs, and this app is the one that has it
	bool                   tv_known     = false; // the system has said what its TV shows (Settings::tv)

	std::vector<SystemInfo> systems; // the page shows the paired ones first, and keeps to this order otherwise
	bool                    searching = false;
	LinkStep                link      = LinkStep::None;
	std::string             system; // the one of `link`, or the last that was
	PairingStep            pairing = PairingStep::None;
	uint32_t               wrong_codes = 0; // since AskForCode: two in a row may come between two frames, and are then one step
	uint32_t               wait_s      = 0; // with Wait and TooManyTries, from when it began
	Problem                problem = Problem::None;
	std::string            problem_note; // why, in a word or two, if known
	std::string            problem_title; // the name of the title that it is about; empty: not known

	std::vector<TitleInfo> titles;
	bool                   titles_known  = false; // false: the list is still on its way
	bool                   may_start     = true;  // what the system lets this device do: start and close titles
	bool                   has_service   = true;  // false: nobody at the system starts and closes titles for anyone, so that this device is not the one that may not
	bool                   service_away  = false; // it has one, which cannot be reached now: so nothing can be started or closed, though a title is seen
	bool                   may_pair      = true;  // false: this app knows its systems in another way than by codes, and the pages do not offer it
	TitleStep              step          = TitleStep::None;
	std::string            title; // the one of `step`
	bool                   tv_only       = false; // it can only be seen at the system itself. It is closed as any other
	bool                   title_seen    = false; // this app has shown its picture already, since it was started there
	int                    player        = 1;     // that the player here is now, however he has become that, or was then and would be again: 1 or 2; 0: he only watches
	std::optional<uint8_t> told_player   = {};    // that the system says he is now, and the pages name: from 1 on, 0: he only watches. None: it does not say so, or it is a VR game
	SecondPlace            second        = SecondPlace::None;
	bool                   watch          = false; // it can be watched only, but for VrGame; false: the system does not know that, and it is not offered
	bool                   second_is_ours = false; // this app is player 2 now, or on its way back there: then `second` is Taken by it

	Settings               settings;
	std::optional<bool>    fullscreen    = {};    // the window is, whatever has made it so: that is what the row says. None: there is none, and it says what was set
	bool                   screen_hdr    = false; // it can show HDR now; false: that setting is grey
	uint32_t               screen_rate   = 60000; // refreshes in 1000 s
	bool                   makes_sdr     = true;  // `brightness` and `tone` count for the title that runs, or none runs; false: it is SDR itself, or is seen in HDR
	bool                   brightens_here = false; // but `brightness` counts all the same: this app does it, for a VR title in a headset,
	bool                   whitens_here   = false; // or for an HDR title's picture that this app makes SDR itself, in a headset without HDR
	[[nodiscard]] int      Brightness() const { return brightens_here ? settings.vr_brightness : settings.brightness; } // that counts now
	bool                   sound_moves   = true;  // it can be heard elsewhere than here; false: that setting is grey
	bool                   plays_on      = false; // the system plays what is heard here as well, whatever `sound` says: its own screen is seen. That setting is grey, and says what is so
	std::string            version;               // of this app, as "0.1.1"; empty: it is not said
	std::string            report;                // where the file is that says how the app started and what went wrong; empty: there is none
	bool                   reporting     = false; // it is being made anew
	SteamEntry             steam         = SteamEntry::NotHere;
	SteamStep              steam_step    = SteamStep::None;
	UpdateState            update;
	PadTrouble             pad_trouble   = PadTrouble::None;
	bool                   trackpads     = false; // a pad with two of them is there,
	bool                   clicks        = false; // and one that this app makes click,
	bool                   deck          = false; // and a Steam Deck's own, with its motion sensor. Their settings are seen only then
	Figures                figures;
	bool                   no_picture    = false; // pictures come and none can be shown: a sign for it, in a headset too
	PanelWay               to_panel;              // with a pad that is there, or the keyboard
	bool                   weak_network  = false; // for some seconds: the sign for it is shown while the title has the screen alone
};

// The title's own pictures, as they are, from its folder sce_sys.
enum class Art : uint8_t {
	Icon,       // icon0: square, 512 * 512. One of another shape is shown whole within a square
	Background, // pic0: 3840 * 2160 or 1920 * 1080
	Logo,       // pic2: a layer over the background and as large, clear but for the logo. In some titles nothing is on it
	Start,      // pic1: what a start shows, with the whole of that layer over it. As large as the background
};

struct TitlePicture {
	int                  width  = 0;
	int                  height = 0;
	std::vector<uint8_t> rgba; // width * height * 4; not multiplied by alpha
};

class AppData {
public:
	virtual ~AppData() = default;

	virtual const AppState& State() = 0;
	// Icons are asked for at the size of their place, the others at one of two sizes: 1280 * 720 for a small screen, 1920 * 1080 for all others. The
	// shape is the picture's own. A greater one is made smaller here, but one of 3840 * 2160 holds up the page for some frames: better before, in
	// another thread. False: not there yet, or there is none; it is asked for again in the next frame. When it is to be shown much larger than
	// before, it is asked for once more.
	virtual bool Picture(const std::string& title, Art kind, int width, int height, TitlePicture& picture) = 0;
	// There is none, for certain. False: it is there or may come, if only when the title that runs is over.
	virtual bool Lacks(const std::string& title, Art kind, int width, int height) = 0;

	virtual void FindAt(const std::string& address) = 0; // the system there joins `systems`, or Problem::NotFound; `system` is as before
	virtual void AskForCode(const std::string& system) = 0; // it shows one. A pairing that is there stays until the code was right
	virtual void SendCode(const std::string& code)  = 0;
	virtual void StopPairing()                      = 0;
	virtual void Connect(const std::string& system) = 0; // to its titles; when nobody there lists them, to the one that runs
	// After a problem: the same, and on to the title that the player saw when it came, or was on his way to.
	virtual void TryAgain(const std::string& system) = 0;
	virtual void Disconnect()                       = 0;
	// It counts at once and here, whether the system is there or not; one that is there is told, so that it takes this device off its list as well. A
	// connection to it ends. If it was found in the network, it stays in `systems` as a new one.
	virtual void Unpair(const std::string& system)  = 0;
	virtual void DismissProblem()                   = 0;

	// `running`: the title that the player saw running and agreed to end; empty: none ran. When another one runs by now, none of these three may do
	// anything.
	virtual void Start(const std::string& title, bool in_vr, const std::string& running) = 0;
	virtual void CloseTitle(const std::string& running) = 0;
	virtual void EndTitle(const std::string& running)   = 0; // from outside, after TitleStep::NoAnswer

	virtual void Continue()   = 0; // to the title's picture, as what he is
	virtual void Play(int player) = 0; // the same, as player 1 or 2 from now on, or 0: only to watch. It is a new choice also when it was the last one too
	virtual void ShowPages()  = 0; // from there; the title goes on
	virtual void WaitLonger() = 0; // after TitleStep::NoAnswer
	virtual void Set(const Settings& settings) = 0;
	virtual void MakeReport() = 0; // anew
	virtual void AddToSteam() = 0;
	virtual void Update()     = 0; // the newer version comes, and the app starts again as that one; when it is Ready, only that
	virtual void Quit()       = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_UI_DATA_H_
