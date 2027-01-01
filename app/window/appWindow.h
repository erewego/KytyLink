#ifndef KYTYLINK_APP_WINDOW_APPWINDOW_H_
#define KYTYLINK_APP_WINDOW_APPWINDOW_H_

#include "app/headset/controllerPad.h"
#include "app/headset/headsetScreen.h"
#include "app/pads/sdlPads.h"
#include "app/player/player.h"
#include "app/report/reportFile.h"
#include "app/system/steamLibrary.h"
#include "app/window/gamescopeFocus.h"
#include "app/window/log.h"
#include "app/window/options.h"
#include "app/window/pagesData.h"
#include "app/window/panelSwitch.h"
#include "app/window/pictureSign.h"
#include "app/window/settingsFile.h"
#include "app/window/steamVrMenu.h"
#include "app/window/windowFeed.h"
#include "app/window/windowPointer.h"
#include "session/appLibrary.h"
#include "session/appSession.h"
#include "session/networkSign.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct ImDrawData;
struct SDL_Window;
union SDL_Event;

namespace KytyLink {

class Pages;
class SdlEvents;
class Updater;
struct PageEvent;

// The app with its face: makes all its parts, and with each refresh of the screen brings them together. All of it in the program's first thread.
//
// It is a window, and goes into the headset for as long as a title is played that is for one (Face::Automatic): the window's screen ends meanwhile, so that it costs nothing, and the session with the
// headset ends when the title does. The connections, the sound and the pads go on. Or all of it is in the headset (Face::Headset): then there is a small window as well, if the system has any, because a
// keyboard needs one, and it can be closed.
class AppWindow {
public:
	// `way`: in place of the headsets of this machine, for a test.
	explicit AppWindow(PFN_xrGetInstanceProcAddr way = nullptr);
	~AppWindow();
	AppWindow(const AppWindow&)            = delete;
	AppWindow& operator=(const AppWindow&) = delete;

	// SDL is begun and ended here too.
	bool Begin(const Options& options, Error& error);
	void End();
	// One refresh. False: it is over, because the player wants it or because of `error`.
	bool Step(Error& error);
	// The file that says what went wrong, as the player finds it; empty: there is none. Until End.
	[[nodiscard]] std::string WhereReport() const;
	// When it is over because a newer version is in this one's place: what is to be started after End. Empty: nothing.
	[[nodiscard]] const std::filesystem::path& Next() const { return m_next; }

	// For tests.
	PagesData&                       Data() { return *m_data; }
	AppLibrary&                      Library() { return *m_library; }
	PlayerScreen&                    TheScreen() { return *m_screen; }
	SessionStatus                    Status() { return m_session->Status(); }
	[[nodiscard]] const Pages&       ThePages() const { return *m_pages; }
	[[nodiscard]] WindowFeed::Counts Pictures() const { return m_feed->All(); }
	[[nodiscard]] SoundFigures       Sound() const { return m_sound->Figures(); }
	[[nodiscard]] bool               TitleHasPads() const { return m_to_title; }
	[[nodiscard]] bool               TitleHasKeys() const { return m_keys_to_title; }
	[[nodiscard]] bool               OnlyVirtualPads() const { return m_pads->IsOnlyVirtual(); }
	[[nodiscard]] bool               InHeadset() const { return m_headset != nullptr; } // now
	[[nodiscard]] SDL_Window*        TheWindow() const { return m_window; } // null: drawn into memory
	HeadsetScreen&                   TheHeadset() { return *m_headset; }
	void                             PretendFront(bool is) { m_front = is; } // the hidden window
	void                             PretendUpdates(std::unique_ptr<Updater> updater); // after Begin
	void                             StillAfter(uint64_t us) { m_still_after = us; }
	void                             PretendGamescope(std::unique_ptr<GamescopeRoot> root) { m_gamescope.Begin(std::move(root), {}); } // that shows it

private:
	static constexpr uint64_t SECOND_US = 1000000;
	static constexpr uint64_t HANDS_US  = 50000; // from the pages to the title
	static constexpr uint64_t ASK_WORN_US = 200000; // (more than SpeedCheck takes for one movement: from so few looks it would say wrong things of the headset)

	static constexpr uint64_t STILL_US = SECOND_US; // so long nothing has moved and nobody has touched anything: longer than the pages wait for anything of their own (Backdrop). Then
	static constexpr uint64_t ROUND_US = 50000;     // they are made so often, for what the network or the system brings,
	static constexpr uint64_t PADS_US  = 8000;      // and it is looked so often whether something was pressed: pads, as their own thread does it, tell only whoever asks

	static constexpr uint64_t MINUTE_US = 60 * SECOND_US;
	static constexpr uint64_t STEAM_US  = 5 * SECOND_US; // it is looked for so often, while that is said on a page

	bool      BeginFace(const Options& options, Error& error);
	void      Leave(); // End without the report's
	void      OpenReport(const Options& options);
	void      MakeReport();
	void      ReportPlaying(uint64_t now_us);
	void      Follow(uint64_t now_us);
	void      FollowSteam(uint64_t now_us);
	void      BeginUpdates();
	void      FollowUpdates();
	void      FollowPadTrouble(uint64_t now_us);
	void      FollowFullscreen();
	[[nodiscard]] static bool OpensWhole(const Settings& settings);
	template <typename... T>
	void Say(const char* format, T... values); // into the log and the report
	static bool Watch(void* self, SDL_Event* event);
	[[nodiscard]] PFN_xrGetInstanceProcAddr Way() const; // to a headset's software; null: none may be asked
	bool      FindHeadset(Error& error);
	bool      FollowTitle(Error& error);
	void      GoIntoHeadset(Error& error);
	void      ComeOutOfHeadset(const char* why, Error& error);
	[[nodiscard]] bool WantsWindow(const SDL_Event& e) const;
	void      FollowTakenOff(const SessionStatus& status, uint64_t now_us);
	void      ShowOn(PlayerScreen& screen);
	void      TellNotWorn(const SessionStatus& status, uint64_t now_us);
	[[nodiscard]] ScreenFigures AllFigures() const;
	bool      BeginSdl(Error& error);
	bool      FindOwnFolder(Error& error);
	bool      MakeWindow(Error& error);
	bool      MakeData(Error& error);
	void      FollowHeadset();
	bool      LookAround(Error& error);
	[[nodiscard]] bool IsStill(uint64_t now_us) const;
	void      WaitWhileStill();
	void      PaintWindow();
	void      FollowPointer(bool title);
	void      ShowPicture();
	PlayerCan Can();
	void      TakeEvents();
	void      ShareOut(uint64_t now_us);
	void      ListenBehind(bool is);
	void      FollowSteamsMenu();
	void      FollowRecentring(uint64_t now_us);
	void      Report(uint64_t now_us);
	void      ReportLibrary();
	void      Sum();
	void      SayUneven(uint64_t now_us, bool over);
	void      FollowNetwork(const SessionStatus& status, uint64_t now_us);
	void      FollowPictures(const SessionStatus& status, uint64_t now_us);
	void      SayNetwork(uint64_t now_us, bool over);

	const PFN_xrGetInstanceProcAddr m_way;
	Options                       m_options;
	Log                           m_log;
	ReportFile                    m_report;
	std::filesystem::path         m_folder; // the report's; empty: there is none
	SessionSecret                 m_secret;
	SDL_Window*                   m_window = nullptr; // null: drawn into memory
	std::unique_ptr<AppSession>   m_session;
	std::unique_ptr<AppLibrary>   m_library;
	std::unique_ptr<SystemList>   m_systems; // null: by a secret
	std::unique_ptr<WindowFeed>   m_feed;
	std::unique_ptr<PagesData>    m_data;
	std::unique_ptr<Pages>        m_pages;
	std::unique_ptr<SdlEvents>    m_events;
	std::unique_ptr<SteamLibrary> m_steam; // null: none on this system, or nothing real may be touched
	std::unique_ptr<Updater>       m_updater; // null: this build or this system has none, or nobody is to be asked
	std::filesystem::path          m_next;
	std::unique_ptr<PlayerScreen>  m_window_screen;    // null: all is in the headset
	std::unique_ptr<HeadsetScreen> m_headset_screen;   // null: none was looked for yet
	PlayerScreen*                  m_screen  = nullptr; // the one of the two that shows; the other one has ended
	HeadsetScreen*                 m_headset = nullptr; // the same, if it is that one
	std::unique_ptr<ControllerPad> m_controllers;      // its
	uint8_t                        m_controllers_number = 0;
	bool                           m_goes_there         = false; // into the headset, for a title
	uint64_t                       m_headset_state      = 0;     // HeadsetState::number, of the last one
	uint64_t                       m_not_worn_at        = 0;     // when the host is to hear that once more
	MenuInTheWay                   m_steamvr_menu;
	SteamVrTool                    m_steamvr;
	bool                           m_is_in_room         = false; // the window is such a picture, or is taken for one
	uint64_t                       m_entered_ns         = 0;     // SDL's time: what was pressed before was not meant for a window that is dark
	bool                           m_taken_off          = false; // the player has come to the window without it: it is asked whether it is worn again,
	uint32_t                       m_taken_off_in       = 0;     // as long as this connection is there,
	uint64_t                       m_ask_worn_at        = 0;     // the next time then
	std::unique_ptr<PlayerSound>  m_sound;
	std::unique_ptr<SdlPads>      m_pads;
	FullscreenKeys                m_fullscreen;
	GamescopeFocus                m_gamescope;
	WindowPointer                 m_pointer;
	bool                          m_clicks_through = false; // SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH
	std::vector<PageEvent>        m_page_events;

	bool     m_begun    = false; // SDL was
	bool     m_plays    = false; // there is a sound device
	bool     m_over     = false;
	bool     m_alone    = false; // the title has the screen, and what is pressed is its
	bool     m_to_title = false; // and the pads know it,
	bool     m_keys_to_title = false; // and keyboard and mouse
	InputOf  m_input_of     = InputOf::App;
	uint64_t m_steams_until = 0; // no page takes a pad or the pointer before that
	bool     m_listens_behind = false; // SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS
	std::atomic<bool> m_behind = false; // the system has put the app away,
	bool     m_rests    = false; // and all of it knows
	bool     m_reports  = false; // the report is being made anew
	bool     m_focused  = false; // the headset is worn, and its own menu closed
	bool     m_front    = true;  // for a window that is hidden or none: as if it were in front
	bool     m_front_said = true; // while the title was seen
	bool     m_silent   = false; // the sound is
	uint8_t  m_speakers = 2;     // of the sound output, as it was said last
	uint64_t m_alone_at = 0;     // m_alone, since when; 0: not
	uint64_t m_front_at = 0;     // and the window in front
	uint64_t m_end_at   = 0;     // 0: until it is closed
	Settings m_settings;         // as the parts have them
	PadSettings m_pad_settings;  // the pads'
	bool     m_whole    = false; // Settings::fullscreen, as the window has followed it,
	uint32_t m_presses  = 0;     // and fullscreen_presses
	uint32_t              m_connection = 0;     // SessionStatus's, and
	bool                  m_wants_full = false; // Settings::full_colour, as they were when room for full colour was last looked for anew
	SettingsFile          m_kept; // and as they are at the next start
	std::filesystem::path m_own;  // the folder for that; empty: there is none

	// What the log said last.
	LinkStep    m_link    = LinkStep::None;
	Problem     m_problem = Problem::None;
	PairingStep m_pairing = PairingStep::None;
	ServiceIs   m_service = ServiceIs::NotKnown;
	LinkStep    m_library_link = LinkStep::None;
	RunStep     m_run     = RunStep::Nothing;
	uint32_t    m_ended   = 0; // the last run that has
	uint32_t    m_there   = 0; // systems that were found or are taken for that,
	uint32_t    m_paired  = 0; // and that are paired
	PadsNow     m_pads_now;
	std::string m_headset_name;
	bool        m_worn              = false;
	bool        m_worn_now          = false; // as the headset says
	bool        m_headset_covers    = false; // HeadsetLook::covered
	bool        m_controllers_there = false;
	uint32_t    m_hdr_nits          = 0; // white of SDR on the screen, which shows HDR; 0: it does not
	bool        m_hdr_runs          = false;
	std::string m_hdr_why;
	std::optional<ScreenLight> m_hdr_told;
	// Of the screen that the window is on, and what it was asked for.
	std::optional<ScreenLight> m_light;
	uint32_t    m_light_of          = 0; // display; 0: none
	float       m_light_room        = 0;
	ScreenWish  m_screen_wish;
	PanelSwitch m_panel;
	uint32_t    m_lost              = 0;
	uint32_t    m_made              = 0;
	uint64_t    m_frames            = 0;
	uint64_t    m_touched_at        = 0; // something came that may change a page
	uint64_t    m_still_after       = STILL_US;
	uint64_t    m_report_at         = 0;
	uint64_t    m_minute_at         = 0;
	bool (*m_steam_runs)()          = nullptr; // null: it does not matter, for it has started this app, or there is none that may be asked about
	uint64_t    m_steam_look_at     = 0;
	bool        m_steam_too         = false;
	FewLines    m_uneven_lines;
	NetworkSign m_network;
	FewLines    m_network_lines;
	bool        m_network_told      = false; // the report has the line that says that it came
	uint32_t    m_network_of        = 0; // connection,
	uint32_t    m_network_second    = 0; // and Figures::second
	PictureSign m_no_picture;
	uint32_t    m_no_picture_of     = 0; // connection
	FewLines    m_no_picture_lines;
	uint64_t    m_unpacked          = 0; // pictures that were counted,
	uint64_t    m_unpack_us         = 0; // and since the last line of the report: all of the time,
	uint32_t    m_unpack_count      = 0;
	uint32_t    m_unpack_most       = 0; // and the longest
	std::pair<uint32_t, uint32_t> m_eyes_told = {}; // ScreenFigures::eyes_width and eyes_height
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_APPWINDOW_H_
