#include "app/window/installWindow.h"

#include "app/player/player.h"
#include "app/system/install.h"
#include "app/ui/installPage.h"
#include "app/ui/sdlEvents.h"
#include "transport/sleeper.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>

namespace KytyLink {

namespace {

// A Steam Frame's desktop is a window of gamescope's, the headset's own compositor, and hands on the variable that switches gamescope's layer for Vulkan on. That layer finds that a window in the desktop is none
// of gamescope's, and asks about it in a box of its own ("Hooking has failed somewhere!"), whose Cancel ends the program. So the installer's window goes without it. The variable is set only while the
// driver is asked for: what this program starts, Steam above all, is not to have it, and the app is to have the layer when Steam starts it.
class WithoutGamescopeLayer {
public:
	WithoutGamescopeLayer() {
		if (const char* before = std::getenv(NAME); before != nullptr) {
			m_before = before;
		}
		setenv(NAME, "1", 1);
	}
	~WithoutGamescopeLayer() { m_before ? setenv(NAME, m_before->c_str(), 1) : unsetenv(NAME); }
	WithoutGamescopeLayer(const WithoutGamescopeLayer&)            = delete;
	WithoutGamescopeLayer& operator=(const WithoutGamescopeLayer&) = delete;

private:
	static constexpr const char* NAME = "DISABLE_GAMESCOPE_WSI"; // (from the layer's manifest)
	std::optional<std::string>   m_before;
};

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
		const WithoutGamescopeLayer without;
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
	} else if (install.Asks()) {
		shown.head    = install.Question();
		shown.buttons = {"Cancel", install.Yes()};
	}
	return shown;
}

int Result(bool failed, bool seen) {
	return failed ? (seen ? INSTALL_FAILED_SEEN : INSTALL_FAILED_NOT_SEEN) : (seen ? INSTALL_SEEN : INSTALL_NOT_SEEN);
}

int Put(InstallWindow* window, const Options& options, InstallPlaces places) {
	Install        install(std::move(places), options.older ? InstallAnswer::Older : options.yes ? InstallAnswer::Yes : InstallAnswer::None);
	const uint64_t end    = options.seconds != 0 ? NowUs() + options.seconds * uint64_t {1000000} : ~uint64_t {0};
	bool           closed = false;
	bool           seen   = false; // how it ended
	int            press  = -1;
	while (!install.IsOver() || (window != nullptr && !closed && press < 0 && NowUs() < end)) { // (closed before the end: it goes on without)
		if (window != nullptr && !closed) {
			window = window->Show(PageOf(install), press, closed) ? window : nullptr;
			seen   = seen || (window != nullptr && install.IsOver());
		} else {
			SDL_Delay(50);
		}
		if (install.Asks() && (window == nullptr || closed || press >= 0 || NowUs() >= end)) {
			if (window != nullptr && press != 1) {
				std::printf("Cancelled.\n");
				return INSTALL_CANCELLED;
			}
			install.Answer(window != nullptr);
			press = -1;
		}
		install.Follow(NowUs());
	}
	for (const auto& line: install.Lines()) {
		std::printf("%s.\n", line.text.c_str());
	}
	std::printf("%s\n", install.Next().c_str());
	std::fprintf(stderr, "%s\n", install.Why().c_str());
	return Result(install.Failed(), seen);
}

// For whoever has to help: the page has no room for it.
void NoteFault(const std::filesystem::path& file, const Error& error) {
	std::fprintf(stderr, "%s\n", error.Text());
	if (FILE* const out = std::fopen(file.c_str(), "ae"); out != nullptr) {
		std::fprintf(out, "removing: %s\n", error.Text());
		std::fclose(out);
	}
}

int TakeAway(InstallWindow* window, const InstallPlaces& places) {
	if (window == nullptr) { // nobody was asked
		std::printf("Not removed.\nThere is no window here to ask in.\n");
		return INSTALL_FAILED_NOT_SEEN;
	}
	const InstallPage::Shown ask = {.head    = "Remove KytyLink?",
	                                .lines   = {},
	                                .next    = "Pairing and settings can stay for a later install.",
	                                .buttons = {"Cancel", "Keep pairing", "Remove all"}};
	int  press  = -1;
	bool closed = false;
	while (press < 0 && !closed) {
		if (!window->Show(ask, press, closed)) {
			return INSTALL_FAILED_NOT_SEEN;
		}
	}
	if (closed || press == 0) {
		return INSTALL_SEEN;
	}
	Error              error;
	const bool         all     = press == 2;
	const Removal      removal = RemoveApp(places, all, error);
	const bool         removed = removal == Removal::Done;
	InstallPage::Shown said {.head = "KytyLink", .lines = {{InstallPage::Mark::Tick, "Removed"}}, .next = "In Steam, remove it by hand: KytyLink, Manage.", .buttons = {"Close"}};
	if (removed && !all) {
		said.lines.push_back({InstallPage::Mark::Tick, "Pairing kept"});
	} else if (!removed) {
		said.lines = {{InstallPage::Mark::Fault, "Not removed"}};
		said.next  = removal == Removal::Open         ? "Close KytyLink, then try again."
		             : removal == Removal::Installing ? "It is being installed. Try again after that."
		                                              : "Some of it is left. Install it again, then remove it.";
		NoteFault(places.own / "install.txt", error);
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
		std::fprintf(stderr, "%s\n", error.Text());
		std::printf("%s.\nGet a new install file from the page of releases.\n", options.task == Task::Remove ? "Not removed" : "Not installed");
		return INSTALL_FAILED_NOT_SEEN;
	}
	places.version    = KYTYLINK_VERSION;
	places.files_only = options.files;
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
