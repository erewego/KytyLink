#include "app/window/appWindow.h"

#include "app/ui/pages.h"
#include "app/ui/sdlEvents.h"
#include "session/secretFile.h"
#include "transport/sleeper.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace KytyLink {

namespace {

const char* NameOf(LinkStep step) {
	return step == LinkStep::Connected ? "connected" : step == LinkStep::Connecting ? "connecting" : "not connected";
}

const char* NameOf(Problem problem) {
	switch (problem) {
		case Problem::None: break;
		case Problem::NotFound: return "nobody is there";
		case Problem::OtherKey: return "the host has another key, or does not know this device any more";
		case Problem::Busy: return "another device is connected, or too many want to be";
		case Problem::NoMemory: return "no memory";
		case Problem::Lost: return "the connection is lost";
		case Problem::NotStarted: return "it does not start";
		case Problem::Ended: return "the title has ended";
		case Problem::Unpaired: return "the host has unpaired this device";
		case Problem::Crashed: return "it crashed the last time";
	}
	return "none";
}

std::string DeviceName() {
#ifdef _WIN32
	const char* name = SDL_getenv("COMPUTERNAME");
	return name != nullptr ? name : "KytyLink";
#else
	std::array<char, 64> name = {};
	return gethostname(name.data(), name.size() - 1) == 0 && name[0] != '\0' ? name.data() : "KytyLink";
#endif
}

void SetFromSdl(Error& error, const char* what) {
	std::array<char, 150> text;
	std::snprintf(text.data(), text.size(), "%s: %s", what, SDL_GetError());
	error.Set(text.data());
}

// A test must not make a controller shake that somebody holds, or be heard. Linux's own driver has no such hint: SdlPads::OnlyVirtual does it there.
void KeepHandsOff() {
	for (const char* driver: {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_RAWINPUT, SDL_HINT_JOYSTICK_DIRECTINPUT, SDL_HINT_JOYSTICK_WGI,
	                          SDL_HINT_JOYSTICK_GAMEINPUT, SDL_HINT_JOYSTICK_MFI, SDL_HINT_JOYSTICK_IOKIT}) {
		SDL_SetHintWithPriority(driver, "0", SDL_HINT_OVERRIDE);
	}
	SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
	SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"); // a window that is not seen is never in front
}

// The renderer still has something to do for the pages' textures, though nothing of them is to be seen: to give their memory back above all.
bool IsBusy(const ImDrawData& pages) {
	return pages.Textures != nullptr && std::any_of(pages.Textures->begin(), pages.Textures->end(), [](const ImTextureData* t) {
		       return t->Status != ImTextureStatus_OK && t->Status != ImTextureStatus_Destroyed;
	       });
}

} // namespace

AppWindow::AppWindow() = default;

AppWindow::~AppWindow() {
	End();
}

bool AppWindow::BeginSdl(Error& error) {
	SDL_SetAppMetadata("KytyLink", nullptr, "kytylink");
	SdlPads::BeforeSdl();
	SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1"); // but for the time that the title has the screen (ShareOut)
	if (m_options.hidden) {
		KeepHandsOff();
	}
	m_begun = true;
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
		if (!m_options.hidden) {
			SetFromSdl(error, "No screen");
			return false;
		}
		SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE); // for its events
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
			SetFromSdl(error, "SDL failed");
			return false;
		}
	}
	if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
		SetFromSdl(error, "No gamepads");
		return false;
	}
	m_plays = SDL_InitSubSystem(SDL_INIT_AUDIO);
	return true;
}

bool AppWindow::MakeWindow(Error& error) {
	if (m_options.hidden && SDL_strcmp(SDL_GetCurrentVideoDriver(), "dummy") == 0) {
		return true;
	}
	const SDL_WindowFlags how = m_options.hidden ? SDL_WINDOW_HIDDEN : m_options.fullscreen ? SDL_WINDOW_FULLSCREEN : 0;
	m_window = SDL_CreateWindow("KytyLink", static_cast<int>(m_options.width), static_cast<int>(m_options.height),
	                            SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | how);
	if (m_window == nullptr) {
		SetFromSdl(error, "No window");
		return false;
	}
	return true;
}

bool AppWindow::MakeData(Error& error) {
	if (!m_options.secret.empty()) {
		m_data = std::make_unique<PagesData>(*m_session, m_secret);
		return ReadSecretFile(m_options.secret, m_secret, error);
	}
	std::filesystem::path folder = m_options.keys;
	if (folder.empty()) {
		char* own = SDL_GetPrefPath(nullptr, "kytylink"); // makes it
		if (own == nullptr) {
			SetFromSdl(error, "No folder");
			return false;
		}
		folder = std::u8string(reinterpret_cast<const char8_t*>(own));
		SDL_free(own);
	}
	FinderSettings finding;
	const bool     finds = !m_options.hidden || !m_options.asks_at.empty(); // (a test does not call into the network)
	ReadAddress(m_options.asks_at.c_str(), finding.only);
	m_systems = std::make_unique<SystemList>(DeviceName().c_str());
	m_data    = std::make_unique<PagesData>(*m_session, *m_systems);
	return m_systems->Begin(folder, finds ? &finding : nullptr, error);
}

bool AppWindow::Begin(const Options& options, Error& error) {
	End();
	m_options = options;
	if (!options.log.empty() && !m_log.Open(options.log)) {
		error.Set("Log unwritable");
		return false;
	}
	if (!BeginSdl(error) || !MakeWindow(error)) {
		return false;
	}
	m_session = std::make_unique<AppSession>(DeviceName().c_str());
	m_feed    = std::make_unique<WindowFeed>(m_session->Player());
	if (!options.trace.empty() && !m_feed->Trace(options.trace)) {
		error.Set("Trace unwritable");
		return false;
	}
	if (!MakeData(error)) {
		return false;
	}
	m_pages  = std::make_unique<Pages>(*m_data);
	m_events = std::make_unique<SdlEvents>();
	ReadyForPages(*m_pages->Context());
	m_screen = MakeScreen({.memory_width = options.width, .memory_height = options.height});
	if (!m_screen->Begin(m_window, *m_feed, error)) {
		return false;
	}
	m_sound = MakeSound();
	if (Error why; !m_plays || !m_sound->Begin(*m_feed, why)) { // the rest is of use without it
		m_plays = false;
		m_log.Line("no sound: %s", why.Any() ? why.Text() : SDL_GetError());
	}
	m_pads = std::make_unique<SdlPads>();
	if (options.hidden) {
		m_pads->OnlyVirtual();
	}
	if (!m_pads->Begin(m_session->Pads(), error)) {
		return false;
	}
	const PlayerCan can = Can();
	m_log.Line("%s, %s, the screen: %ux%u, %.3f Hz", m_window != nullptr ? SDL_GetCurrentVideoDriver() : "into memory", m_screen->Figures().card, can.width,
	           can.height, can.rate / 1000.0);
	m_data->Follow(m_session->Status(), can, NowUs());
	Settings settings;
	settings.picture = {options.picture_width, options.picture_height};
	m_data->Set(settings);
	if (!options.connect.empty()) {
		const std::string system = m_data->AddSystem(options.connect);
		if (system.empty()) {
			error.Set("Wrong address");
			return false;
		}
		Address      ignored;
		Introduction by;
		if (m_systems == nullptr || m_systems->WayTo(system, ignored, by)) { // else the player picks it, and gets the page for the code
			m_data->Connect(system);
		}
	}
	const uint64_t now = NowUs();
	m_report_at        = now + SECOND_US;
	m_end_at           = options.seconds != 0 ? now + options.seconds * SECOND_US : 0;
	return true;
}

void AppWindow::End() {
	if (m_pads != nullptr) {
		m_pads->End();
	}
	if (m_sound != nullptr) {
		m_sound->End();
	}
	if (m_screen != nullptr) {
		m_screen->End();
		Sum();
	}
	m_pads.reset();
	m_sound.reset();
	m_screen.reset();
	m_events.reset();
	m_pages.reset();
	m_data.reset();
	m_systems.reset();
	m_feed.reset();
	m_session.reset(); // says goodbye to the host
	if (m_window != nullptr) {
		SDL_DestroyWindow(std::exchange(m_window, nullptr));
	}
	if (std::exchange(m_begun, false)) {
		SDL_Quit();
	}
	m_secret     = {};
	m_log        = {};
	m_fullscreen = {};
	m_settings   = {};
	m_pads_now   = {};
	m_plays = m_over = m_alone = m_to_title = false;
	m_alone_at                              = 0;
	m_link                                  = LinkStep::None;
	m_problem                               = Problem::None;
	m_lost                                  = 0;
}

bool AppWindow::Step(Error& error) {
	const uint64_t now = NowUs();
	TakeEvents();
	if (m_pads->TakePanelChord() && m_alone) {
		m_data->OpenPanel();
	}
	m_data->Follow(m_session->Status(), Can(), now);
	int width  = static_cast<int>(m_options.width);
	int height = static_cast<int>(m_options.height);
	if (m_window != nullptr) {
		SDL_GetWindowSizeInPixels(m_window, &width, &height);
	}
	ImDrawData* pages = m_pages->Frame(width, height, now);
	m_alone           = m_pages->Alone();
	ShareOut(now);
	Report(now);
	if (!m_screen->Draw(m_data->ShowsTitle(), m_alone && !IsBusy(*pages) ? nullptr : pages, error)) {
		m_log.Line("the end: %s", error.Text());
		return false;
	}
	return !m_over && !m_data->IsOver() && (m_end_at == 0 || now < m_end_at);
}

PlayerCan AppWindow::Can() {
	PlayerCan can = m_screen->Can();
	can.sound     = m_plays;
	return can;
}

void AppWindow::TakeEvents() {
	int width  = static_cast<int>(m_options.width);
	int height = static_cast<int>(m_options.height);
	if (m_window != nullptr) {
		SDL_GetWindowSize(m_window, &width, &height);
	}
	for (SDL_Event e; SDL_PollEvent(&e);) {
		if (e.type == SDL_EVENT_QUIT) {
			m_over = true;
		}
		if (m_window != nullptr && m_fullscreen.Take(e, m_window)) {
			continue;
		}
		m_page_events.clear();
		m_events->Take(e, width, height, m_page_events); // (always: it knows what is held)
		if (m_alone) { // it is the title's, and also the Escape that opens the panel is not to close it at once
			continue;
		}
		for (const auto& to: m_page_events) {
			m_pages->Take(to);
		}
	}
}

// Whose the pads, keyboard and mouse are, and what the player has set.
void AppWindow::ShareOut(uint64_t now_us) {
	const bool front = m_window == nullptr || m_options.hidden || (SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS) != 0;
	const bool title = m_alone && front;
	m_alone_at       = !title ? 0 : m_alone_at != 0 ? m_alone_at : now_us;
	// The pads' thread hears of a press a little after this one: the one that has sent the pages away must not be the title's too.
	if (const bool to_title = title && now_us >= m_alone_at + HANDS_US; to_title != m_to_title) {
		m_to_title = to_title;
		m_pads->ToTitle(to_title);
	}

	const PadsNow pads  = m_pads->Now();
	const bool    mouse = title && pads.keyboard;
	m_feed->LooksAtKeys(title && pads.pads == 0);
	if (m_window != nullptr && !m_options.hidden) {
		if (SDL_GetWindowRelativeMouseMode(m_window) != mouse) {
			SDL_SetWindowRelativeMouseMode(m_window, mouse);
		}
		if (SDL_CursorVisible() == title) {
			title ? SDL_HideCursor() : SDL_ShowCursor();
		}
	}
	if (const bool sleeps = !m_alone || m_options.hidden; SDL_ScreenSaverEnabled() != sleeps) { // nobody touches the PC while playing with a pad
		sleeps ? SDL_EnableScreenSaver() : SDL_DisableScreenSaver();
	}

	const Settings& wanted = m_data->State().settings;
	if (wanted.controllers != m_settings.controllers) {
		m_pads->Set({.controllers = wanted.controllers});
	}
	if (wanted.sound != m_settings.sound) {
		m_sound->Silent(wanted.sound == SoundAt::Tv);
	}
	m_settings = wanted;
}

void AppWindow::Report(uint64_t now_us) {
	if (!m_log.Is()) {
		return;
	}
	const auto status = m_session->Status();
	const auto pads   = m_pads->Now();
	const auto screen = m_screen->Figures();
	if (status.link != m_link || status.problem != m_problem) {
		m_link            = status.link;
		m_problem         = status.problem;
		const Error error = m_session->LastError();
		if (status.link == LinkStep::Connected) {
			m_log.Line("connected: %ux%u%s, %u pictures/s%s", status.agreed.width, status.agreed.height, status.agreed.eyes ? " for both eyes" : "",
			           status.agreed.rate / 1000, status.agreed.sound ? "" : ", no sound");
		} else {
			m_log.Line("%s; %s%s%s", NameOf(status.link), status.problem != Problem::None ? NameOf(status.problem) : "", error.Any() ? ": " : "", error.Text());
		}
	}
	if (pads != m_pads_now) {
		m_pads_now = pads;
		m_log.Line("%u pads%s%s%s", pads.pads, pads.keyboard ? ", keyboard and mouse are one" : "", pads.other_way ? ", not all in the way that was chosen" : "",
		           pads.needs_cable ? ", a DualSense without its cable" : "");
	}
	if (screen.lost != m_lost) {
		m_lost = screen.lost;
		m_log.Line("the graphics card was lost and is back");
	}
	if (now_us < m_report_at) {
		return;
	}
	m_report_at = std::max(m_report_at + SECOND_US, now_us);
	if (status.link == LinkStep::Connected) {
		const auto& f     = status.figures;
		const auto  sound = m_sound->Figures();
		m_log.Line("%u pictures/s of %ux%u, %u ms, %u Mbit/s, lost %u.%u %%; unpacked in %u us, drawn in %u; sound waits %.0f ms, %llu pieces missing",
		           f.frames_per_second, f.shown.width, f.shown.height, f.delay_ms, f.mbit_per_second, f.lost_per_mille / 10, f.lost_per_mille % 10, screen.decode_us,
		           screen.draw_us, static_cast<double>(sound.waiting_ms), static_cast<unsigned long long>(sound.missing));
	}
}

void AppWindow::Sum() {
	const auto pictures = m_feed->All();
	const auto screen   = m_screen->Figures();
	const auto sound    = m_sound != nullptr ? m_sound->Figures() : SoundFigures {};
	const auto n        = [](uint64_t v) { return static_cast<unsigned long long>(v); };
	m_log.Line("in all %llu pictures taken, %llu with holes, %llu left out; %llu shown, %llu refused; %llu frames drawn", n(pictures.taken), n(pictures.holes),
	           n(pictures.passed), n(screen.pictures), n(screen.refused), n(screen.frames));
	m_log.Line("sound: %llu pieces, %llu missing, ran dry %u times, cut %u times", n(sound.pieces), n(sound.missing), sound.dry, sound.cut);
}

} // namespace KytyLink
