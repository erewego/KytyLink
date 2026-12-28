#ifndef KYTYLINK_APP_WINDOW_APPWINDOW_H_
#define KYTYLINK_APP_WINDOW_APPWINDOW_H_

#include "app/pads/sdlPads.h"
#include "app/player/player.h"
#include "app/window/log.h"
#include "app/window/options.h"
#include "app/window/pagesData.h"
#include "app/window/windowFeed.h"
#include "session/appSession.h"

#include <cstdint>
#include <memory>
#include <vector>

struct ImDrawData;
struct SDL_Window;

namespace KytyLink {

class Pages;
class SdlEvents;
struct PageEvent;

// The app with a window: makes all its parts, and with each refresh of the screen brings them together. All of it in the program's first thread.
class AppWindow {
public:
	AppWindow();
	~AppWindow();
	AppWindow(const AppWindow&)            = delete;
	AppWindow& operator=(const AppWindow&) = delete;

	// SDL is begun and ended here too.
	bool Begin(const Options& options, Error& error);
	void End();
	// One refresh. False: it is over, because the player wants it or because of `error`.
	bool Step(Error& error);

	// For tests.
	PagesData&                       Data() { return *m_data; }
	PlayerScreen&                    TheScreen() { return *m_screen; }
	SessionStatus                    Status() { return m_session->Status(); }
	[[nodiscard]] const Pages&       ThePages() const { return *m_pages; }
	[[nodiscard]] WindowFeed::Counts Pictures() const { return m_feed->All(); }
	[[nodiscard]] SoundFigures       Sound() const { return m_sound->Figures(); }
	[[nodiscard]] bool               TitleHasPads() const { return m_to_title; }
	[[nodiscard]] bool               OnlyVirtualPads() const { return m_pads->IsOnlyVirtual(); }

private:
	static constexpr uint64_t SECOND_US = 1000000;
	static constexpr uint64_t HANDS_US  = 50000; // from the pages to the title

	bool      BeginSdl(Error& error);
	bool      MakeWindow(Error& error);
	bool      MakeData(Error& error);
	PlayerCan Can();
	void      TakeEvents();
	void      ShareOut(uint64_t now_us);
	void      Report(uint64_t now_us);
	void      Sum();

	Options                       m_options;
	Log                           m_log;
	SessionSecret                 m_secret;
	SDL_Window*                   m_window = nullptr; // null: drawn into memory
	std::unique_ptr<AppSession>   m_session;
	std::unique_ptr<SystemList>   m_systems; // null: by a secret
	std::unique_ptr<WindowFeed>   m_feed;
	std::unique_ptr<PagesData>    m_data;
	std::unique_ptr<Pages>        m_pages;
	std::unique_ptr<SdlEvents>    m_events;
	std::unique_ptr<PlayerScreen> m_screen;
	std::unique_ptr<PlayerSound>  m_sound;
	std::unique_ptr<SdlPads>      m_pads;
	FullscreenKeys                m_fullscreen;
	std::vector<PageEvent>        m_page_events;

	bool     m_begun    = false; // SDL was
	bool     m_plays    = false; // there is a sound device
	bool     m_over     = false;
	bool     m_alone    = false; // the title has the screen, and what is pressed is its
	bool     m_to_title = false; // and the pads know it
	uint64_t m_alone_at = 0;     // since when; 0: not
	uint64_t m_end_at   = 0;     // 0: until it is closed
	Settings m_settings;         // as the parts have them

	// What the log said last.
	LinkStep m_link      = LinkStep::None;
	Problem  m_problem   = Problem::None;
	PadsNow  m_pads_now;
	uint32_t m_lost      = 0;
	uint64_t m_report_at = 0;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_WINDOW_APPWINDOW_H_
