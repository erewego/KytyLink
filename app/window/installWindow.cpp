#include "app/window/installWindow.h"

#include "app/player/player.h"
#include "app/system/install.h"
#include "app/ui/installPage.h"
#include "app/ui/sdlEvents.h"
#include "transport/sleeper.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <optional>
#include <utility>

namespace KytyLink {

namespace {

// Nothing plays here.
class NoFeed final: public PlayerFeed {
public:
	bool                 Wait(uint64_t /*until_us*/) override { return false; }
	const PictureToShow* TakePicture(uint64_t /*now_us*/, uint64_t /*next_us*/) override { return nullptr; }
	void                 Shown(uint32_t /*number*/, uint64_t /*at_us*/) override {}
	bool                 TakeOverlay(std::span<uint8_t> /*room*/, OverlayChange& /*change*/) override { return false; }
	void                 TakeOverlayAgain() override {}
	bool                 TakeSound(uint64_t /*now_us*/, SoundToPlay& /*piece*/) override { return false; }
};

class InstallWindow {
public:
	~InstallWindow() {
		if (m_screen != nullptr) {
			m_screen->End();
		}
		m_page.reset();
		if (m_window != nullptr) {
			SDL_DestroyWindow(m_window);
		}
		SDL_Quit();
	}

	bool Begin(Error& error) {
		SDL_SetAppMetadata("KytyLink", nullptr, "kytylink");
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
			error.Set("No screen");
			return false;
		}
		m_window = SDL_CreateWindow("KytyLink", InstallPage::WIDTH, InstallPage::HEIGHT, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
		if (m_window == nullptr) {
			error.Set("No window");
			return false;
		}
		m_page = std::make_unique<InstallPage>();
		ReadyForPages(*m_page->Context());
		m_screen = MakeScreen();
		return m_screen->Begin(m_window, m_feed, error);
	}

	// One refresh. False: the window cannot go on.
	bool Show(const InstallPage::Shown& shown, int& pressed, bool& closed) {
		int       width  = 0;
		int       height = 0;
		SDL_Event event;
		SDL_GetWindowSize(m_window, &width, &height);
		while (SDL_PollEvent(&event)) {
			closed = closed || event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED;
			m_events.Take(event, width, height, m_taken);
		}
		for (const auto& e: std::exchange(m_taken, {})) {
			if (const int button = m_page->Take(e); button >= 0) {
				pressed = button;
			}
		}
		SDL_GetWindowSizeInPixels(m_window, &width, &height);
		Error error;
		return m_screen->Draw(false, m_page->Frame(width, height, NowUs(), shown), error);
	}

private:
	NoFeed                        m_feed;
	SdlEvents                     m_events;
	std::vector<PageEvent>        m_taken;
	std::unique_ptr<InstallPage>  m_page;
	std::unique_ptr<PlayerScreen> m_screen;
	SDL_Window*                   m_window = nullptr;
};

InstallPage::Shown PageOf(const Install& install) {
	InstallPage::Shown shown {.head = "KytyLink " KYTYLINK_VERSION, .lines = {}, .next = install.Next(), .buttons = {}};
	for (const auto& line: install.Lines()) {
		shown.lines.push_back({line.is == InstallLine::Is::Done ? InstallPage::Mark::Tick : line.is == InstallLine::Is::Fault ? InstallPage::Mark::Fault : InstallPage::Mark::Turns, line.text});
	}
	if (install.IsOver()) {
		shown.buttons = {"Close"};
	}
	return shown;
}

int Result(bool failed, bool seen) {
	return failed ? (seen ? INSTALL_FAILED_SEEN : INSTALL_FAILED_NOT_SEEN) : (seen ? INSTALL_SEEN : INSTALL_NOT_SEEN);
}

int Put(InstallWindow* window, const Options& options, InstallPlaces places) {
	Install        install(std::move(places));
	const uint64_t end    = options.seconds != 0 ? NowUs() + options.seconds * uint64_t {1000000} : ~uint64_t {0};
	bool           closed = false;
	int            press  = -1;
	while (!install.IsOver() || (window != nullptr && !closed && press < 0 && NowUs() < end)) { // (closed before the end: it goes on without)
		if (window != nullptr && !closed && !window->Show(PageOf(install), press, closed)) {
			window = nullptr;
		}
		if (window == nullptr || closed) {
			SDL_Delay(50);
		}
		install.Follow(NowUs());
	}
	for (const auto& line: install.Lines()) {
		std::printf("%s.\n", line.text.c_str());
	}
	std::printf("%s\n", install.Next().c_str());
	std::fprintf(stderr, "%s\n", install.Why().c_str());
	return Result(install.Failed(), window != nullptr);
}

int TakeAway(InstallWindow* window, const InstallPlaces& places) {
	if (window == nullptr) { // nobody was asked
		std::printf("KytyLink has no window here, and nothing was removed.\n");
		return INSTALL_FAILED_NOT_SEEN;
	}
	const InstallPage::Shown ask = {.head    = "Remove KytyLink?",
	                                .lines   = {},
	                                .next    = "The paired systems and the settings can stay, for when you install it again.",
	                                .buttons = {"Remove, keep pairing", "Remove everything", "Cancel"}};
	int  press  = -1;
	bool closed = false;
	while (press < 0 && !closed) {
		if (!window->Show(ask, press, closed)) {
			return INSTALL_FAILED_NOT_SEEN;
		}
	}
	if (closed || press == 2) {
		return INSTALL_SEEN;
	}
	Error              error;
	const bool         removed = RemoveApp(places, press == 1, error);
	InstallPage::Shown said {.head = "KytyLink", .lines = {}, .next = "In Steam it is removed by hand: KytyLink, Manage, Remove non-Steam game from your library.", .buttons = {"Close"}};
	if (removed) {
		said.lines = {{InstallPage::Mark::Tick, press == 1 ? "Removed, with pairing and settings" : "Removed. Pairing and settings are kept"}};
	} else {
		said.lines = {{InstallPage::Mark::Fault, "Not removed"}, {InstallPage::Mark::Fault, error.Text()}};
		said.next  = "";
	}
	press = -1;
	while (press < 0 && !closed && window->Show(said, press, closed)) {
	}
	return removed ? INSTALL_SEEN : INSTALL_FAILED_SEEN;
}

} // namespace

int RunInstall(const Options& options) {
	InstallPlaces places;
	Error         error;
	if (!FindInstallPlaces(options.steam, places, error)) {
		std::printf("%s\n", error.Text());
		return INSTALL_FAILED_NOT_SEEN;
	}
	std::optional<InstallWindow> window;
	if (!options.hidden) {
		window.emplace();
		if (!window->Begin(error)) {
			std::fprintf(stderr, "no window: %s\n", error.Text());
			window.reset();
		}
	}
	InstallWindow* const shown = window ? &*window : nullptr;
	return options.task == Task::Remove ? TakeAway(shown, places) : Put(shown, options, std::move(places));
}

} // namespace KytyLink
