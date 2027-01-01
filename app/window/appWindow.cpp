#include "app/window/appWindow.h"

#include "app/headset/mayBeThere.h"
#include "app/system/thisSystem.h"
#include "app/ui/look.h"
#include "app/ui/pages.h"
#include "app/player/fit.h"
#include "app/ui/sdlEvents.h"
#include "app/update/updater.h"
#include "app/window/windowPlace.h"
#include "session/secretFile.h"
#include "transport/sleeper.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>

#ifdef KYTYLINK_SETS_ICON
extern const unsigned char WINDOW_ICON[]; // (part.cmake)
extern const size_t        WINDOW_ICON_BYTES;
extern const unsigned char WINDOW_ICON_LARGE[]; // twice as wide
extern const size_t        WINDOW_ICON_LARGE_BYTES;
#endif

namespace KytyLink {

namespace {

constexpr int SMALL_WIDTH  = 480; // of the window beside a headset
constexpr int SMALL_HEIGHT = 270;

constexpr uint64_t NOT_WORN_US = 50000; // so often the host hears that nobody wears the headset, as it does from one that lies there

const char* NameOf(LinkStep step) {
	return step == LinkStep::Connected ? "connected" : step == LinkStep::Connecting ? "connecting" : "not connected";
}

const char* NameOf(PairingStep step) {
	switch (step) {
		case PairingStep::None: break;
		case PairingStep::Checking: return "the code is checked";
		case PairingStep::WrongCode: return "wrong code";
		case PairingStep::Wait: return "no code yet";
		case PairingStep::TooManyTries: return "too many tries";
	}
	return "nothing to be said";
}

const char* NameOf(RunStep step) {
	switch (step) {
		case RunStep::Nothing: break;
		case RunStep::Starting: return "starts";
		case RunStep::Loading: return "loads";
		case RunStep::Running: return "runs";
		case RunStep::Closing: return "closes";
		case RunStep::NoAnswer: return "does not answer";
	}
	return "does not run";
}

const char* NameOf(RunEnd why) {
	switch (why) {
		case RunEnd::Unknown: break;
		case RunEnd::Quit: return "by its player there";
		case RunEnd::Asked: return "asked by an app";
		case RunEnd::Crashed: return "it crashed";
		case RunEnd::OutOfMemory: return "no memory there";
		case RunEnd::NotStarted: return "it did not start";
		case RunEnd::Stopped: return "from outside";
	}
	return "not known how";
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
		case Problem::OutsideSteam: return "Steam has not started it";
		case Problem::TitleCrashed: return "the title has crashed";
		case Problem::TitleClosed: return "another device has closed the title";
		case Problem::TvOnly: return "the title runs, and can only be seen at the system";
		case Problem::TitleStopped: return "the title was ended from outside";
		case Problem::NotClosed: return "the title was not closed";
	}
	return "none";
}

const char* NameOf(GripFault why) {
	switch (why) {
		case GripFault::None: break;
		case GripFault::NotOpened: return ", a Steam Controller vibrates simply: the system does not open it a second time";
		case GripFault::NotIt: return ", a Steam Controller vibrates simply: it does not say that it knows the reports for its grips";
		case GripFault::Refused: return ", a Steam Controller vibrates simply: its grips did not take what was sent";
		case GripFault::Slow: return ", a Steam Controller vibrates simply: its grips took too long";
	}
	return "";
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
}

// What a desktop shows for a window that it does not know by its name: when the app is not in the system's menu, or in gamescope, which has none. False: it has no icon, and is as good without.
bool SetIcon([[maybe_unused]] SDL_Window* window) {
#ifdef KYTYLINK_SETS_ICON
	const auto   read  = [](const unsigned char* bytes, size_t size) { return SDL_LoadPNG_IO(SDL_IOFromConstMem(bytes, size), true); };
	SDL_Surface* icon  = read(WINDOW_ICON, WINDOW_ICON_BYTES);
	SDL_Surface* large = read(WINDOW_ICON_LARGE, WINDOW_ICON_LARGE_BYTES);
	const bool   set   = icon != nullptr && (large == nullptr || SDL_AddSurfaceAlternateImage(icon, large)) && SDL_SetWindowIcon(window, icon);
	SDL_DestroySurface(large);
	SDL_DestroySurface(icon);
	return set;
#else
	return true;
#endif
}

// gamescope does it, and says it to nobody. In a headset its pointer is a laser, which is no finger.
bool MakesMouseOfFingers() {
	const auto place = WindowPlace::Here();
	return place.gamescope && !WindowPointer::Choose(place, ThisSystem::Switch("KYTYLINK_POINTER")).dot;
}

// A pad says these all the time, also when it lies on the table. What the pages make of them is seen by that.
bool IsChatter(const SDL_Event& e) {
	switch (e.type) {
		case SDL_EVENT_JOYSTICK_AXIS_MOTION:
		case SDL_EVENT_JOYSTICK_BATTERY_UPDATED:
		case SDL_EVENT_JOYSTICK_UPDATE_COMPLETE:
		case SDL_EVENT_GAMEPAD_AXIS_MOTION:
		case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
		case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
		case SDL_EVENT_GAMEPAD_UPDATE_COMPLETE:
		case SDL_EVENT_SENSOR_UPDATE: return true;
		default: return false;
	}
}

// The renderer still has something to do for the pages' textures, though nothing of them is to be seen: to give their memory back above all.
bool IsBusy(const ImDrawData& pages) {
	return pages.Textures != nullptr && std::any_of(pages.Textures->begin(), pages.Textures->end(), [](const ImTextureData* t) {
		       return t->Status != ImTextureStatus_OK && t->Status != ImTextureStatus_Destroyed;
	       });
}

} // namespace

AppWindow::AppWindow(PFN_xrGetInstanceProcAddr way): m_way(way) {}

AppWindow::~AppWindow() {
	End();
}

PFN_xrGetInstanceProcAddr AppWindow::Way() const {
	return m_way != nullptr || m_options.hidden ? m_way : XrLoader(); // no real one is touched by a test
}

// The one that the player has asked for all of the app to be in.
bool AppWindow::FindHeadset(Error& error) {
	m_goes_there = m_options.face == Face::Automatic && Way() != nullptr;
	if (m_options.face != Face::Headset) {
		return true;
	}
	m_report.Step("look for a headset");
	m_headset_screen = MakeHeadsetScreen(Way());
	if (m_headset_screen->Find(error) == HeadsetScreen::Found::No) {
		return false;
	}
	error.Clear();
	m_headset_screen->WaitForOne();
	m_screen = m_headset = m_headset_screen.get();
	return true;
}

// Into the headset and out of it, as the title wants it.
bool AppWindow::FollowTitle(Error& error) {
	if (m_goes_there && m_data->WantsHeadset() != (m_headset != nullptr)) {
		m_headset == nullptr ? GoIntoHeadset(error) : ComeOutOfHeadset(m_taken_off ? "nobody wears it, and the player is at the window" : "the title is not seen any more", error);
	}
	return !error.Any();
}

// Two devices at once would only take each other's memory, and a window's refresh would hold up the headset's: so the window's screen ends first. Before that it is looked whether there is a headset, and
// without one nothing changes. `error`: the window does not come back either.
void AppWindow::GoIntoHeadset(Error& error) {
	Error why;
	m_report.Step("look for a headset");
	if (m_headset_screen == nullptr) {
		m_headset_screen = MakeHeadsetScreen(Way());
		m_headset_screen->Use(&m_report, m_folder);
	}
	const bool lay_there = std::exchange(m_taken_off, false);
	bool       there     = lay_there;
	if (there) {
	} else if (m_way == nullptr && !HeadsetMayBeThere()) {
		why.Set("its software is not there, or does not run");
	} else {
		there = m_headset_screen->Find(why) == HeadsetScreen::Found::Yes;
	}
	bool shows = false;
	if (there) {
		ReportPlaying(NowUs());
		Error ignored; // (it ends anyway)
		int   width = static_cast<int>(m_options.width), height = static_cast<int>(m_options.height);
		m_window != nullptr ? void(SDL_GetWindowSizeInPixels(m_window, &width, &height)) : void();
		m_window_screen->Draw(false, m_pages->Only(Text::InTheHeadset, width, height, NowUs()), ignored); // and not a picture that stands still
		m_window_screen->End();
		shows = m_headset_screen->Begin(nullptr, *m_feed, why);
	}
	if (!shows) {
		m_headset_screen->End();
		m_data->NoHeadset();
		Say("no headset, the window shows the title: %s", why.Text());
		if (there && m_window_screen->Begin(m_window, *m_feed, error)) {
			ShowOn(*m_window_screen);
		}
		return;
	}
	m_headset     = m_headset_screen.get();
	m_controllers = std::make_unique<ControllerPad>(m_controllers_number);
	ShowOn(*m_headset);
	FollowHeadset();
	SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
	if (m_window != nullptr && !m_options.hidden) {
		SDL_SetWindowRelativeMouseMode(m_window, false);
	}
	FollowPointer(false);
	m_entered_ns = SDL_GetTicksNS();
	m_eyes_told  = {};
	if (!lay_there && (!m_options.hidden || !m_options.steamvr.empty()) && m_steamvr.Find(m_options.steamvr)) {
		m_steamvr_menu.Entered(NowUs());
	}
	Say("into the headset, for the title");
}

// Its software ends as well, and not only the session: else it would have to be answered all the time, and may keep the display at a rate that it has chosen for us. But when it was only taken off, it is to
// go on in there as soon as somebody puts it on.
void AppWindow::ComeOutOfHeadset(const char* why, Error& error) {
	ReportPlaying(NowUs());
	m_controllers->Leave(m_session->Pads());
	m_controllers.reset();
	m_steamvr_menu.Left();
	bool worn      = false;
	m_taken_off    = m_taken_off && m_headset_screen->Rest(worn);
	m_taken_off_in = m_session->Status().connection;
	m_taken_off ? void() : m_headset_screen->End();
	m_headset = nullptr;
	m_data->OutOfHeadset();
	m_session->HasNoHeadset();
	m_not_worn_at = 0;
	m_focused = m_worn = m_worn_now = m_controllers_there = m_headset_covers = false;
	SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_NORMAL);
	Say("out of the headset: %s", why);
	m_report.Step("the screen");
	if (m_window_screen->Begin(m_window, *m_feed, error)) {
		ShowOn(*m_window_screen);
	}
}

// Escape or a click in the window while the headset lies there. Whoever wears it cannot mean the window.
bool AppWindow::WantsWindow(const SDL_Event& e) const {
	const bool pressed = (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE && !e.key.repeat) || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
	return pressed && m_goes_there && m_headset != nullptr && !m_worn_now && e.common.timestamp > m_entered_ns;
}

// The title goes on meanwhile, and is seen in there again when the headset is put on.
void AppWindow::FollowTakenOff(const SessionStatus& status, uint64_t now_us) {
	if (!m_taken_off || m_headset != nullptr || now_us < m_ask_worn_at) {
		return;
	}
	m_ask_worn_at = now_us + ASK_WORN_US;
	bool       worn  = false;
	const bool plays = status.connection != 0 && status.connection == m_taken_off_in;
	if (!plays || !m_headset_screen->Rest(worn)) {
		m_taken_off = false;
		m_headset_screen->End();
		Say("the headset is not waited for any more: %s", plays ? "it is gone" : "the title is");
	} else if (worn) {
		Say("the headset is worn again");
		m_data->Continue();
	}
}

// It has begun. What is looked at in its figures is how they change.
void AppWindow::ShowOn(PlayerScreen& screen) {
	m_screen           = &screen;
	const auto figures = screen.Figures();
	m_lost             = figures.lost;
	m_frames           = figures.frames;
	m_unpacked         = figures.pictures;
	m_feed->AnotherScreen(m_session->Status().picture);
	screen.Set(m_screen_wish); // the other one may have been told of another light meanwhile
}

// The host still has a headset from us while the window shows the pages. Datagrams get lost, so it is not said only once.
void AppWindow::TellNotWorn(const SessionStatus& status, uint64_t now_us) {
	if (m_goes_there && m_headset == nullptr && status.headset && m_headset_state != 0 && now_us >= m_not_worn_at) {
		m_not_worn_at = now_us + NOT_WORN_US;
		m_session->Headset({.number = m_headset_state});
	}
}

// Those of the screen that shows, with what the other one has drawn before.
ScreenFigures AppWindow::AllFigures() const {
	ScreenFigures all = m_screen->Figures();
	const PlayerScreen* const other = m_headset != nullptr ? m_window_screen.get() : m_headset_screen.get();
	if (other != nullptr) {
		const auto more = other->Figures();
		all.frames += more.frames;
		all.pictures += more.pictures;
		all.holes += more.holes;
		all.refused += more.refused;
	}
	return all;
}

bool AppWindow::BeginSdl(Error& error) {
	SDL_SetAppMetadata("KytyLink", nullptr, "kytylink");
	SdlPads::BeforeSdl();
	SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1"); // but for the time that the title has the screen (ShareOut)
	if (m_options.hidden) {
		KeepHandsOff();
	}
	ListenBehind(m_options.hidden || m_headset != nullptr);
	if (m_headset != nullptr) {
		SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
	}
	SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "0"); // the headset's software has to be answered also then
	SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
	m_begun = true;
	m_report.Step("SDL");
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
		if (!m_options.hidden && m_headset == nullptr) {
			SetFromSdl(error, "No screen");
			return false;
		}
		SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE); // for its events
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
			SetFromSdl(error, "SDL failed");
			return false;
		}
	}
	SDL_AddEventWatch(Watch, this); // (not sooner: a start of SDL that failed takes it away)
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
	if (m_headset != nullptr && ThisSystem::ONLY_HEADSET) {
		return true;
	}
	if (m_headset != nullptr) { // it does without
		m_window = SDL_CreateWindow("KytyLink", SMALL_WIDTH, SMALL_HEIGHT, m_options.hidden ? SDL_WINDOW_HIDDEN : 0);
		m_window != nullptr ? void(SetIcon(m_window)) : void();
		PaintWindow();
		return true;
	}
	const SDL_WindowFlags how = (m_options.hidden ? SDL_WINDOW_HIDDEN : 0) | (m_options.fullscreen.value_or(false) ? SDL_WINDOW_FULLSCREEN : 0);
	m_window = SDL_CreateWindow("KytyLink", static_cast<int>(m_options.width), static_cast<int>(m_options.height),
	                            SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | how);
	if (m_window == nullptr) {
		SetFromSdl(error, "No window");
		return false;
	}
	if (!SetIcon(m_window)) {
		m_log.Line("the window has no icon: %s", SDL_GetError());
	}
	return true;
}

// For what is kept: with a secret there is none.
bool AppWindow::FindOwnFolder(Error& error) {
	if (!m_options.secret.empty()) {
		return true;
	}
	m_own = !m_options.keys.empty() ? m_options.keys : ThisSystem::OwnFolder();
	if (m_own.empty()) {
		SetFromSdl(error, "No folder");
		return false;
	}
	return true;
}

bool AppWindow::MakeData(Error& error) {
	if (!m_options.secret.empty()) {
		m_data = std::make_unique<PagesData>(*m_session, *m_library, m_secret);
		return ReadSecretFile(m_options.secret, m_secret, error);
	}
	FinderSettings finding;
	const bool     finds = !m_options.hidden || !m_options.asks_at.empty(); // (a test does not call into the network)
	ReadAddress(m_options.asks_at.c_str(), finding.only);
	m_systems = std::make_unique<SystemList>(ThisSystem::DeviceName().c_str());
	m_data    = std::make_unique<PagesData>(*m_session, *m_library, *m_systems, m_own / "art");
	return m_systems->Begin(m_own, finds ? &finding : nullptr, error);
}

// The small one beside the headset: there is nothing on it.
void AppWindow::PaintWindow() {
	SDL_Surface* surface = m_window != nullptr ? SDL_GetWindowSurface(m_window) : nullptr;
	if (surface != nullptr) {
		const ImVec4 ground = ImGui::ColorConvertU32ToFloat4(Style::GROUND);
		SDL_ClearSurface(surface, ground.x, ground.y, ground.z, 1);
		SDL_UpdateWindowSurface(m_window);
	}
}

bool AppWindow::Begin(const Options& options, Error& error) {
	End();
	m_next.clear();
	OpenReport(options);
	const bool begun = BeginFace(options, error);
	if (begun) {
		m_report.Started();
	} else {
		m_report.Fault(error.Text());
	}
	return begun;
}

std::string AppWindow::WhereReport() const {
	return m_report.Is() ? ThisSystem::Shown(m_report.File()) : "";
}

void AppWindow::OpenReport(const Options& options) {
	m_folder = !options.report.empty() ? options.report : options.hidden ? std::filesystem::path() : ThisSystem::OpenFolder();
	m_panel.Begin(m_folder);
	if (!m_report.Open(m_folder)) {
		m_folder.clear();
		return;
	}
	m_report.Line("KytyLink " KYTYLINK_VERSION ". There are no names, addresses or serial numbers in this file");
	m_report.Line("device: %s", ThisSystem::Model().c_str());
	m_panel.ByFile() ? m_report.Line("KYTYLINK_PANEL=file: a file \"panel\" beside this one says how a title's numbers are read") : void();
	m_report.Line("system: %s", ThisSystem::Version().c_str());
	m_report.Line("processor: %s, %d cores, %d MB", sizeof(void*) == 8 ? SDL_GetPlatform() : "32 bits", SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM());
	!options.in_memory.empty() ? m_report.Line(options.in_memory.c_str()) : void();
}

template <typename... T>
void AppWindow::Say(const char* format, T... values) {
	std::array<char, 400> text;
	if constexpr (sizeof...(values) == 0) {
		std::snprintf(text.data(), text.size(), "%s", format);
	} else {
		std::snprintf(text.data(), text.size(), format, values...);
	}
	m_log.Line(text.data());
	m_report.Line(WithoutPlaces(text.data()).c_str());
}

// Android says these from within SDL_PollEvent, and only here.
bool SDLCALL AppWindow::Watch(void* self, SDL_Event* event) {
	auto& behind = static_cast<AppWindow*>(self)->m_behind;
	if (event->type == SDL_EVENT_DID_ENTER_BACKGROUND) {
		behind = true;
	} else if (event->type == SDL_EVENT_WILL_ENTER_FOREGROUND) {
		behind = false;
	}
	return true;
}

bool AppWindow::BeginFace(const Options& options, Error& error) {
	m_options = options;
	if (!options.log.empty() && !m_log.Open(options.log)) {
		error.Set("Log unwritable");
		return false;
	}
	if (!FindHeadset(error) || !BeginSdl(error) || !FindOwnFolder(error)) {
		return false;
	}
	Settings settings;
	m_kept.Open(m_own.empty() ? m_own : m_own / "settings", settings);
	m_whole              = settings.fullscreen;
	m_presses            = settings.fullscreen_presses;
	m_options.fullscreen = m_options.fullscreen.value_or(OpensWhole(settings)); // (at once: a window that grows after it was seen flickers)
	if (!MakeWindow(error)) {
		return false;
	}
	m_session = std::make_unique<AppSession>(ThisSystem::DeviceName().c_str());
	m_session->MarksVideo(options.mark_video);
	m_library = std::make_unique<AppLibrary>();
	m_feed    = std::make_unique<WindowFeed>(m_session->Player());
	if (!options.trace.empty() && !m_feed->Trace(options.trace)) {
		error.Set("Trace unwritable");
		return false;
	}
	if (!options.fkat.empty() && !m_feed->Fkat(options.fkat)) {
		error.Set("FKAT unwritable");
		return false;
	}
	if (!MakeData(error)) {
		return false;
	}
	m_pages  = std::make_unique<Pages>(*m_data);
	m_events = std::make_unique<SdlEvents>();
	ReadyForPages(*m_pages->Context());
	m_data->HasReport(WhereReport());
	const bool      asks  = !options.hidden || !options.steam.empty();
	const SteamHere steam = options.has_steam != nullptr ? *options.has_steam : asks ? FindSteam(options.steam) : SteamHere {}; // once, for all that want to know something of it
	if (asks) {
		m_steam_runs = steam.from_it ? nullptr : steam.runs;
		m_steam      = MakeSteamLibrary(steam);
	}
	BeginUpdates();
	if (!options.not_by_steam.empty()) {
		Say("not started through Steam: %s", options.not_by_steam.c_str());
	}
	if (options.no_controllers) {
		m_data->IsOutsideSteam();
	}
	if (m_report.BrokeBefore()) {
		m_data->HasCrashed(ThisSystem::Shown(m_folder / "report-before.txt"));
	}
	m_screen_wish = {.memory_width = options.width, .memory_height = options.height, .fkat = !options.fkat.empty(), .picture_test = options.picture_test, .always = ThisSystem::Switch("KYTYLINK_DRAW") == "always"};
	m_screen_wish.always ? Say("KYTYLINK_DRAW=always: a page is drawn at each refresh, also when it stands still") : void();
	// On a desktop Steam draws its overlay with the app's own pictures, and says nothing of it. In its Gaming Mode gamescope does that.
	if (steam.from_it && !WindowPlace::Here().IsForOneTitle() && !m_screen_wish.always) {
		m_screen_wish.always = true;
		Say("started by Steam on a desktop: a page is drawn at each refresh, for Steam's overlay");
	}
	m_is_in_room = ((!options.hidden && WindowPlace::Here().IsHeadset()) || !options.steamvr.empty()) && m_steamvr.Find(options.steamvr);
	if (options.picture_test && m_headset == nullptr) {
		constexpr const char* ONLY_THERE = "the picture test is seen in a headset only: with --headset, or when a VR game goes there";
		std::printf("%s\n", ONLY_THERE);
		Say("%s", ONLY_THERE);
	}
	if (m_headset == nullptr) {
		const auto pointer = WindowPointer::Choose(WindowPlace::Here(), ThisSystem::Switch("KYTYLINK_POINTER"));
		m_pointer.Begin(pointer.dot);
		if (const auto place = WindowPlace::Here(); place.IsForOneTitle() && !m_options.hidden) {
			auto root = FindGamescopeRoot(place.display);
			Say("%s", root != nullptr ? "gamescope tells when Steam's menu is open: pads and keys rest then" : "gamescope cannot be asked here whether Steam's menu is open: pads that are used directly go on under it");
			m_gamescope.Begin(std::move(root), place.display);
		}
		m_events->FingersAsMouse(MakesMouseOfFingers());
		*pointer.why != '\0' ? Say("the pointer is %s: %s", pointer.dot ? "a dot" : "the system's arrow", pointer.why) : void();
		m_window_screen = MakeScreen(m_screen_wish);
		m_screen        = m_window_screen.get();
	}
	m_report.Step(m_headset != nullptr ? "the headset" : "the screen");
	m_screen->Use(&m_report, m_folder);
	if (!m_screen->Begin(m_headset == nullptr ? m_window : nullptr, *m_feed, error)) {
		return false;
	}
	m_report.Step("sound");
	m_sound = MakeSound();
	if (Error why; !m_plays || !m_sound->Begin(*m_feed, why)) { // the rest is of use without it
		m_plays = false;
		Say("no sound: %s", why.Any() ? why.Text() : SDL_GetError());
	}
	m_report.Step("pads");
	m_pads = std::make_unique<SdlPads>();
	m_pads->FromSteam(steam.from_it);
	m_pads->FingersAsMouse(MakesMouseOfFingers());
	m_pads->KeepGripMark(m_own.empty() ? m_own : m_own / "grips-on");
	if (options.hidden) {
		m_pads->OnlyVirtual();
	}
	if (m_goes_there) {
		m_controllers_number = m_pads->Reserve(true);
		m_data->MayGoIntoHeadset();
	} else if (m_headset != nullptr) {
		m_controllers_number = m_pads->Reserve();
		m_controllers        = std::make_unique<ControllerPad>(m_controllers_number);
		FollowHeadset();
	}
	if (!m_pads->Begin(m_session->Pads(), error)) {
		return false;
	}
	const PlayerCan can = Can();
	Say("%s, %s, the screen: %ux%u, %.3f Hz", m_headset != nullptr ? "in a headset" : m_window != nullptr ? SDL_GetCurrentVideoDriver() : "into memory",
	           m_screen->Figures().card, can.width, can.height, can.rate / 1000.0);
	m_data->Follow(m_session->Status(), can, NowUs());
	if (options.picture_width != 0) { // (what was said at the start counts, and is what the settings page says)
		settings.picture = {options.picture_width, options.picture_height};
	}
	m_data->Set(settings);
	m_data->FullColour(options.full_colour);
	m_data->Paces(options.pacing);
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
	m_minute_at        = now + MINUTE_US;
	m_end_at           = options.seconds != 0 ? now + options.seconds * SECOND_US : 0;
	return true;
}

void AppWindow::End() {
	Leave();
	m_report.Close();
}

void AppWindow::Leave() {
	m_updater.reset();
	if (m_library != nullptr) { // both at once: either may have to wait for its end
		m_library->Disconnect();
		m_session->Disconnect();
	}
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
	m_kept.Close();
	m_own.clear();
	m_pads.reset();
	m_sound.reset();
	m_controllers.reset();
	m_headset = nullptr;
	m_screen  = nullptr;
	m_window_screen.reset();
	m_headset_screen.reset();
	m_goes_there = m_taken_off      = false;
	m_steamvr_menu.Left();
	m_steamvr.End();
	m_is_in_room = false;
	m_headset_state = m_not_worn_at = m_ask_worn_at = m_entered_ns = 0;
	m_pad_settings  = {};
	m_events.reset();
	m_pages.reset();
	m_steam.reset();
	m_data.reset();
	m_systems.reset();
	m_library.reset();
	m_feed.reset();
	m_session.reset(); // says goodbye to the host
	m_pointer.End();
	if (m_window != nullptr) {
		SDL_DestroyWindow(std::exchange(m_window, nullptr));
	}
	if (std::exchange(m_begun, false)) {
		ThisSystem::KeepWifiAwake(false);
		SDL_RemoveEventWatch(Watch, this);
		SDL_Quit();
	}
	m_behind = false;
	m_rests = m_reports = false;
	m_unpacked = m_unpack_us = 0;
	m_unpack_count = m_unpack_most = 0;
	m_secret     = {};
	m_log        = {};
	m_fullscreen = {};
	m_clicks_through = false; // (SDL forgets it at its end)
	m_settings   = {};
	m_whole      = false;
	m_pads_now   = {};
	m_headset_name.clear();
	m_plays = m_over = m_alone = m_to_title = m_keys_to_title = m_focused = false;
	m_listens_behind = false; // (as m_clicks_through)
	m_gamescope.End();
	m_input_of     = InputOf::App;
	m_steams_until = 0;
	m_worn = m_worn_now = m_controllers_there = m_silent = false;
	m_front = m_front_said                  = true;
	m_alone_at = m_front_at                 = 0;
	m_link                                  = LinkStep::None;
	m_problem                               = Problem::None;
	m_pairing                               = PairingStep::None;
	m_service                               = ServiceIs::NotKnown;
	m_library_link                          = LinkStep::None;
	m_run                                   = RunStep::Nothing;
	m_ended                                 = 0;
	m_there = m_paired                      = 0;
	m_hdr_nits                              = 0;
	m_hdr_runs                              = false;
	m_hdr_why.clear();
	m_hdr_told.reset();
	m_light.reset();
	m_light_of   = 0;
	m_light_room = 0;
	m_lost                                  = 0;
	m_made                                  = 0;
	m_frames                                = 0;
	m_touched_at                            = 0;
	m_uneven_lines                          = {};
	m_no_picture_lines                      = {};
	m_eyes_told                             = {};
	m_network                               = {};
	m_network_lines                         = {};
	m_network_told                          = false;
	m_network_of = m_network_second         = 0;
}

// The app's own pages in the window, no title and no way to one, and nothing moves. Whatever is not sure of that goes on at each refresh.
bool AppWindow::IsStill(uint64_t now_us) const {
	const uint64_t same_since = m_screen->Figures().same_since;
	return m_headset == nullptr && !m_taken_off && same_since != 0 && now_us >= same_since + m_still_after && now_us >= m_touched_at + m_still_after && !m_pages->Holds() && m_session->Status().link == LinkStep::None;
}

// Then there is no refresh to keep up with: until something is pressed, or for a little while.
void AppWindow::WaitWhileStill() {
	uint64_t now = NowUs();
	if (!IsStill(now)) {
		return;
	}
	const uint64_t until   = now + ROUND_US;
	const uint64_t touched = m_touched_at;
	while (true) {
		FollowSteamsMenu();
		TakeEvents();
		now = NowUs();
		FollowRecentring(now);
		if (m_touched_at != touched || m_over || now >= until) {
			break;
		}
		if (m_options.hidden || SDL_HasJoystick()) { // (SDL itself would look at a pad each millisecond, and at a hidden window too)
			SDL_DelayNS(std::min(PADS_US, until - now) * 1000);
		} else {
			SDL_WaitEventTimeout(nullptr, static_cast<Sint32>((until - now + 999) / 1000));
		}
	}
	m_pages->Rested(now);
}

bool AppWindow::Step(Error& error) {
	m_report.Beat();
	WaitWhileStill();
	if (!FollowTitle(error) || (m_headset != nullptr && !LookAround(error))) {
		m_log.Line("the end: %s", error.Text());
		m_report.Fault(error.Text());
		return false;
	}
	const uint64_t now = NowUs();
	FollowSteamsMenu();
	TakeEvents();
	FollowRecentring(now);
	Follow(now);
	const bool chord = m_pads->TakePanelChord();
	if (((m_controllers != nullptr && m_controllers->TakeChord()) || chord) && m_alone && !m_taken_off) { // (the Escape that brings the app back to the window is this chord too)
		m_data->OpenPanel();
	}
	m_session->Watched(m_data->ShowsTitle() && !m_rests && (m_headset != nullptr ? m_worn_now : m_window == nullptr || (SDL_GetWindowFlags(m_window) & SDL_WINDOW_MINIMIZED) == 0));
	auto status        = m_session->Status();
	status.figures.hdr         = m_screen->Figures().hdr;
	status.figures.hdr_refused = m_screen->Figures().hdr_refused;
	m_feed->Agreed(status.agreed, now);
	if (m_headset == nullptr && status.agreed.title_light != m_screen_wish.title_light) {
		m_screen_wish.title_light = status.agreed.title_light;
		m_screen->Set(m_screen_wish);
	}
	TellNotWorn(status, now);
	FollowTakenOff(status, now);
	m_data->Follow(status, Can(), now);
	if (m_headset != nullptr) {
		const auto& state         = m_data->State();
		m_screen_wish.hdr         = state.settings.hdr;
		m_screen_wish.title_light = status.agreed.title_light;
		m_screen_wish.brightness = state.settings.vr_brightness;
		m_screen_wish.sdr_white  = static_cast<float>(PagesData::WhiteOf(state.settings.brightness));
		m_screen_wish.panel      = m_panel.Is(now);
		m_headset->Set(m_screen_wish);
	}
	FollowNetwork(status, now);
	FollowPictures(status, now);
	int width  = static_cast<int>(m_options.width);
	int height = static_cast<int>(m_options.height);
	if (m_headset != nullptr) {
		width  = static_cast<int>(m_headset->PagesSize().width);
		height = static_cast<int>(m_headset->PagesSize().height);
	} else if (m_window != nullptr) {
		SDL_GetWindowSizeInPixels(m_window, &width, &height);
	}
	ImDrawData* pages = m_pages->Frame(width, height, now);
	m_alone           = m_pages->Alone();
	if (const char* pressed = m_pages->Pressed(); pressed != nullptr) {
		m_log.Line("a press of the pointer: %s", pressed);
	}
	ShareOut(now);
	Report(now);
	if (!m_screen->Draw(m_data->ShowsTitle(), m_alone && pages->TotalVtxCount == 0 && !IsBusy(*pages) ? nullptr : pages, error)) {
		m_log.Line("the end: %s", error.Text());
		m_report.Fault(error.Text());
		return false;
	}
	const bool over = m_over || m_data->IsOver() || (m_end_at != 0 && now >= m_end_at);
	over ? m_report.Asked(m_data->IsOver() ? "by the player" : m_over ? "the headset has ended it" : "its time is up") : void();
	return !over;
}

// What the system and the player want of the app beside playing.
void AppWindow::Follow(uint64_t now_us) {
	if (m_behind != m_rests) {
		m_rests = m_behind;
		Say("%s", m_rests ? "put away" : "in front again");
		m_rests ? m_data->Rest() : m_data->WakeUp();
		if (m_plays && !m_sound->Rest(m_rests)) {
			Say("the sound does not come back: %s", SDL_GetError());
		}
	}
	const auto status = m_session->Status();
	ThisSystem::KeepWifiAwake(!m_rests && status.link == LinkStep::Connected);
	if (m_headset != nullptr) {
		m_headset->Pace(m_data->ShowsTitle() ? std::max(status.agreed.rate, 1000u) : 0);
		m_headset->MayFollow(!status.picture); // from its first picture on the title's room is where it is
	}
	if (m_data->TakeWantsReport()) {
		MakeReport();
	}
	FollowSteam(now_us);
	FollowUpdates();
	FollowPadTrouble(now_us);
	FollowFullscreen();
	if (const bool wants = m_data->State().settings.full_colour; status.connection != m_connection || wants != m_wants_full) {
		m_connection = status.connection;
		m_wants_full = wants;
		m_screen->TryFullColourAgain();
	}
	m_session->Paces(m_headset != nullptr ? Pacing::Off : m_data->Paces()); // (also while the window has the pages and the title is in there)
	const auto screen = m_screen->Figures();
	if (m_reports && !screen.looks) {
		m_reports = false;
		m_report.Line("made");
	}
	m_data->Reporting(m_reports);
	if (screen.pictures != m_unpacked) {
		m_unpacked = screen.pictures;
		m_unpack_us += screen.decode_us;
		m_unpack_count++;
		m_unpack_most = std::max(m_unpack_most, screen.decode_us);
	}
	if (now_us >= m_minute_at) {
		m_minute_at = now_us + MINUTE_US;
		ReportPlaying(now_us);
	}
}

void AppWindow::FollowSteam(uint64_t now_us) {
	if (m_steam == nullptr) {
		return;
	}
	if (m_data->TakeWantsSteam()) {
		m_steam->Add();
	}
	m_steam->Follow(now_us);
	m_data->HasSteam(m_steam->Entry(), m_steam->Step());
	if (const std::string news = m_steam->TakeNews(); !news.empty()) {
		Say("Steam: %s", news.c_str());
	}
}

// Only while the pages are seen, which is where it is said: to look for Steam takes some milliseconds.
void AppWindow::FollowPadTrouble(uint64_t now_us) {
	const PadsNow pads = m_pads->Now();
	bool          too  = m_steam_too && pads.steam_pad;
	if (pads.steam_pad && m_steam_runs != nullptr && !m_alone && now_us >= m_steam_look_at) {
		m_steam_look_at = now_us + STEAM_US;
		too             = m_steam_runs();
	}
	if (too != m_steam_too) {
		m_steam_too = too;
		Say("%s", too ? "Steam runs too while a Steam Controller is used directly: it may press keys and move the mouse with it" : "no more: Steam beside a Steam Controller that is used directly");
	}
	m_data->HasPanelWay(m_controllers != nullptr && m_controllers->IsThere() ? m_controllers->ToPanel() : pads.pads != 0 ? PanelWay {PanelWay::By::Shoulders, m_events->Look()} : PanelWay {});
	m_data->HasTrackpads(pads.trackpads, pads.clicks, pads.deck);
	m_data->HasPadTrouble(pads.no_right ? PadTrouble::NoRight : m_steam_too ? PadTrouble::SteamToo : PadTrouble::None);
}

// The window, when nobody has said at the start how. In a window of 1280x720 on a screen where nothing is beside it there would only be a border.
bool AppWindow::OpensWhole(const Settings& settings) {
	return settings.fullscreen_chosen ? settings.fullscreen : WindowPlace::Here().IsForOneTitle();
}

// Only when the player changes it on the page. F11 and what was said at the start are for now, and stay until then.
void AppWindow::FollowFullscreen() {
	const auto& settings = m_data->State().settings;
	const bool  wanted   = settings.fullscreen;
	const bool  same     = wanted == std::exchange(m_whole, wanted) && settings.fullscreen_presses == std::exchange(m_presses, settings.fullscreen_presses);
	if (m_window == nullptr || m_headset != nullptr) {
		return;
	}
	const auto is = [this] { return (SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN) != 0; };
	if (!same && is() != wanted) {
		SDL_SetWindowFullscreen(m_window, wanted);
	}
	m_data->IsFullscreen(is());
}

// By the player's wish: how it stands, and the graphics card is looked at once more.
void AppWindow::MakeReport() {
	m_report.Step("a new report");
	ReportPlaying(NowUs());
	m_screen->LookAgain();
	m_reports = true;
}

void AppWindow::ReportPlaying(uint64_t /*now_us*/) {
	const auto status = m_session->Status();
	const auto screen = AllFigures();
	const auto n      = [](uint64_t v) { return static_cast<unsigned long long>(v); };
	const auto ms     = [](uint64_t us) { return static_cast<double>(us) / 1000.0; };
	if (status.link == LinkStep::Connected) {
		const auto& f     = status.figures;
		const auto  sound = m_sound->Figures();
		m_report.Line("%u pictures/s of %ux%u%s%s, delay %u ms, %u Mbit/s, lost %u.%u %%; unpacked in %.2f ms, %.2f at most; sound: %llu pieces missing, ran dry %u times%s", f.frames_per_second,
		              f.shown.width, f.shown.height, status.agreed.eyes ? " for both eyes" : "", IsFullColour(status.agreed.codec) ? " in 4:4:4" : "", f.delay_ms, f.mbit_per_second, f.lost_per_mille / 10, f.lost_per_mille % 10,
		              ms(m_unpack_count != 0 ? m_unpack_us / m_unpack_count : 0), ms(m_unpack_most), n(sound.missing), sound.dry, sound.channels == 8 ? ", in 7.1" : sound.channels == 6 ? ", in 5.1" : "");
	}
	if (const auto sent = m_session->TakeSent(); sent.seconds != 0) {
		m_report.Line("sent to the host: %u packets/s, %u at most%s", sent.all / sent.seconds, sent.most, sent.marked ? ", marked as video" : m_options.mark_video ? ", not marked: the system refused" : "");
	}
	if (m_pads->Now().deck) {
		const auto held = m_pads->HeldAt();
		m_report.Line("gyro aim: %s; the Deck is held at %s degrees (0: it lies on its back, 90: it stands upright, 180: the screen is down)",
		              m_pad_settings.gyro == GyroAim::Yaw ? "yaw" : m_pad_settings.gyro == GyroAim::Player ? "player space" : "roll", held ? std::to_string(*held).c_str() : "unknown");
	}
	const std::string heat = ThisSystem::Heat();
	m_report.Line("in all %llu pictures shown, %llu with holes, %llu refused; %llu frames drawn in %.2f ms%s%s", n(screen.pictures), n(screen.holes), n(screen.refused), n(screen.frames),
	              ms(screen.draw_us), heat.empty() ? "" : "; ", heat.c_str());
	if (m_headset != nullptr) {
		m_report.Line("%llu refreshes of the headset missed, at %.1f Hz, said to be %.1f", n(screen.missed), screen.rate / 1000.0, screen.said_rate / 1000.0);
		if (const std::pair eyes {screen.eyes_width, screen.eyes_height}; eyes.first != 0 && eyes != std::exchange(m_eyes_told, eyes)) { // (it is the same for hours)
			m_report.Line("each eye drawn at %ux%u", screen.eyes_width, screen.eyes_height);
		}
	}
	if (const auto paced = m_session->TakePaced(); paced.Any()) {
		std::array<char, 300> text;
		paced.Say(text);
		m_report.Line("%s", text.data());
		for (const bool waiting: {true, false}) {
			if (paced.Say(waiting, text)) {
				m_report.Line("%s", text.data());
			}
		}
	}
	if (const auto more = m_uneven_lines.TakeLeftOut(); more.lines != 0) {
		m_report.Line("%u more seconds were uneven, a picture stayed %.1f ms at most", more.lines, ms(more.gap_us));
	}
	m_unpack_us    = 0;
	m_unpack_count = 0;
	m_unpack_most  = 0;
}

// Whether the network is so weak that the player is told.
void AppWindow::FollowNetwork(const SessionStatus& status, uint64_t now_us) {
	if (status.connection != m_network_of) {
		SayNetwork(now_us, true);
		m_network_of     = status.connection;
		m_network_second = 0;
		m_network.Begin();
		for (auto* const lines: {&m_uneven_lines, &m_network_lines, &m_no_picture_lines}) {
			lines->Anew();
		}
	}
	if (status.link == LinkStep::Connected) {
		if (status.figures.second != std::exchange(m_network_second, status.figures.second)) {
			m_network.Second(now_us, status.figures.weakness);
		}
		SayUneven(now_us, false);
		SayNetwork(now_us, false);
	}
	m_data->HasWeakNetwork(m_network.Is());
}

// Whether pictures come and none can be shown. The player is told, and the report why; nothing is started anew, for that would hide what is wrong.
void AppWindow::FollowPictures(const SessionStatus& status, uint64_t now_us) {
	const auto screen = m_screen->Figures();
	const bool was    = m_no_picture.Is();
	if (status.connection != m_no_picture_of) {
		m_no_picture_of = status.connection;
		m_no_picture.Begin();
	}
	m_no_picture.Look(now_us, screen.refused_now);
	if (!was && m_no_picture.Is()) {
		const auto&           f = screen.refused_one;
		std::array<char, 300> text;
		SDL_snprintf(text.data(), text.size(), "pictures come and none can be shown: %s. %u so far; the last one: %ux%u, coding %u, colours %u, %u bits", screen.refused_why, screen.refused_now, f.coded_width,
		             f.coded_height, static_cast<unsigned>(f.codec), static_cast<unsigned>(f.colour), f.bits);
		m_log.Line("%s", text.data());
		if (m_no_picture_lines.May(now_us, 0)) {
			m_report.Line("%s", text.data());
		}
	}
	m_data->HasNoPicture(m_no_picture.Is());
}

// When the sign comes, and when it goes. The report gets both lines or none, and the log all.
void AppWindow::SayNetwork(uint64_t now_us, bool over) {
	std::array<char, 500> text;
	if (m_network.Say(text, over)) {
		m_log.Line(text.data());
		const bool comes = m_network.Is() && !over;
		m_network_told   = comes ? m_network_lines.May(now_us, 0) : m_network_told;
		if (m_network_told) {
			m_report.Line(text.data());
		}
	}
}

// The seconds in which something was uneven, and at the end of a connection the sum. The report gets only some of them, the log all.
void AppWindow::SayUneven(uint64_t now_us, bool over) {
	std::array<char, 380> text;
	for (Evenness::Second second; m_session->TakeUneven(now_us, over, second);) {
		m_network.Uneven(second);
		Evenness::Say(second, text);
		m_log.Line(text.data());
		if (m_uneven_lines.May(now_us, second.shown_gap_us)) {
			m_report.Line(text.data());
		}
	}
	if (const auto all = m_session->AllEvenness(); over && all.seconds != 0) {
		Evenness::Say(all, text);
		m_log.Line(text.data());
		m_report.Last(text.data());
	}
}

// What kind of headset it is: one that is waited for may come at any time.
void AppWindow::FollowHeadset() {
	m_data->InHeadset(m_headset->FollowsEyes());
	m_session->HasHeadset(m_headset->FollowsEyes() && m_data->State().settings.eyes);
}

// Waits for the headset's next picture. Where the player is goes to the title, and what the controllers do to it or to the pages.
bool AppWindow::LookAround(Error& error) {
	if (m_session->TakeWantsRecentre()) {
		m_headset->Recentre();
	}
	m_headset->FiguresAt(m_data->State().settings.figures);
	HeadsetLook look;
	if (!m_headset->Look(look, error)) {
		return false;
	}
	if (look.figures) {
		Settings settings = m_data->State().settings;
		settings.figures  = *look.figures;
		m_data->Set(settings);
		Say("the player has put the emulator's figures somewhere else at the hand");
	}
	m_headset_state = std::max(m_headset_state, look.state.number);
	if (m_goes_there && (look.lost || look.over)) {
		m_data->HeadsetGone();
		ComeOutOfHeadset(look.lost ? "it is lost" : "the player has left it", error);
		return !error.Any();
	}
	FollowHeadset();
	m_over     = m_over || look.over;
	m_focused  = look.focused;
	m_worn_now = look.state.worn;
	if (!look.lost && look.covered != std::exchange(m_headset_covers, look.covered)) { // (one that is lost says nothing new)
		Say("%s", !look.covered ? "the player is back in the headset" : look.state.worn ? "the headset's own menu is open: the title is told" : "the headset is off: the title is told that it is covered");
	}
	if (m_steamvr_menu.Close(look.state.worn, look.focused, NowUs())) {
		Say("SteamVR's menu is still open before the title: it is %s", m_steamvr.Ask("--hidedashboard") ? "asked to close it" : "not asked, for it still does something else");
	}
	if (!m_data->State().settings.eyes) {
		look.state.gaze.reset();
	}
	m_session->Headset(look.state);
	if (look.recentred) {
		m_session->Recentre();
	}
	m_page_events.clear();
	m_controllers->Swap(m_data->State().settings.swaps_buttons);
	m_controllers->Gyro(m_session->Status().agreed.eyes ? std::nullopt : std::optional(m_data->State().settings.gyro_hand == GyroHand::Right ? RIGHT : LEFT));
	m_controllers->Take(look.controllers, look.focused && look.state.worn, m_headset->PagesPlane(), NowUs(), m_page_events);
	for (const auto& to: m_page_events) {
		if (!m_alone) {
			m_pages->Take(to);
		}
	}
	m_controllers->Serve(m_session->Pads());
	const auto strongest = m_session->Strongest(m_controllers->Number());
	m_headset->Shake(m_to_title ? strongest : std::array<float, 2> {});
	m_headset->Show(m_alone ? std::nullopt : m_controllers->Pointing(), !m_alone); // (without pages the screen shows no controllers either: that is the net below this one)
	return true;
}

PlayerCan AppWindow::Can() {
	PlayerCan can = m_screen->Can();
	can.sound     = m_plays;
	if (m_plays && m_sound != nullptr) {
		const uint8_t speakers = m_sound->Speakers(NowUs());
		can.sound_channels     = m_options.stereo ? uint8_t {2} : speakers;
		if (speakers != std::exchange(m_speakers, speakers)) {
			Say("the sound's output is %s%s", speakers == 8 ? "7.1" : speakers == 6 ? "5.1" : "stereo", speakers != 2 && m_options.stereo ? ", and the title's sound comes in stereo as was asked" : "");
		}
	}
	if (can.hdr && m_headset == nullptr && m_window != nullptr) {
		// Asked again when it is another screen, or the system has other numbers for it: these are SDL's, from the same place, and cost nothing.
		const auto  display = SDL_GetDisplayForWindow(m_window);
		const auto  about   = SDL_GetWindowProperties(m_window);
		const float room    = SDL_GetFloatProperty(about, SDL_PROP_WINDOW_HDR_HEADROOM_FLOAT, 0) * SDL_GetFloatProperty(about, SDL_PROP_WINDOW_SDR_WHITE_LEVEL_FLOAT, 0);
		if (display != m_light_of || room != m_light_room) {
			m_light_of   = display;
			m_light_room = room;
			m_light      = ThisSystem::LightOf(SDL_GetPointerProperty(SDL_GetDisplayProperties(display), SDL_PROP_DISPLAY_WINDOWS_HMONITOR_POINTER, nullptr));
		}
		can.light = m_light;
	} else {
		m_light_of = 0;
	}
	return can;
}

void AppWindow::TakeEvents() {
	int width  = static_cast<int>(m_options.width);
	int height = static_cast<int>(m_options.height);
	if (m_window != nullptr) {
		SDL_GetWindowSize(m_window, &width, &height);
	}
	m_events->Swap(m_data->State().settings.swaps_buttons);
	for (SDL_Event e; SDL_PollEvent(&e);) {
		m_touched_at = IsChatter(e) ? m_touched_at : NowUs();
		if (e.type < SDL_EVENT_KEY_DOWN) { // about the app, its window or a screen
			m_screen->DrawAnew();
		}
		if (e.type == SDL_EVENT_QUIT) { // (SDL makes that of SIGTERM as well)
			m_over = true;
			m_report.Asked("it was closed");
		}
		m_pointer.Take(e);
		if (m_headset != nullptr) {
			e.type == SDL_EVENT_WINDOW_EXPOSED && !m_goes_there ? PaintWindow() : void();
		} else if (m_window != nullptr && m_input_of == InputOf::App && m_fullscreen.Take(e, m_window)) {
			continue;
		}
		m_page_events.clear();
		m_events->Take(e, width, height, m_page_events); // (always: it knows what is held)
		if (WantsWindow(e)) {
			m_taken_off = true;
			m_data->HeadsetGone();
			continue;
		}
		// A key that comes all the same is the app's: gamescope gives it none that Steam's menu takes, but those of Steam's own keyboard.
		const bool key = e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP;
		if (m_alone || (!key && (m_input_of == InputOf::Steam || NowUs() < m_steams_until || (m_input_of == InputOf::Other && !m_listens_behind)))) { // it is the title's, and also the Escape that opens the panel is not to close it at once; or it is Steam's, or another program's
			m_events->NoFinger(); // (one that goes up later, over a page, has pressed nothing there)
			continue;
		}
		m_touched_at = m_page_events.empty() ? m_touched_at : NowUs();
		for (auto& to: m_page_events) {
			to.dot = m_headset != nullptr; // the mouse cannot be seen in there
			m_pages->Take(to);
		}
	}
	m_page_events.clear();
	m_events->Closed(m_page_events);
	for (const auto& to: m_page_events) {
		m_pages->Take(to);
	}
}

// The one in the window. A title has the whole screen, and none.
void AppWindow::FollowPointer(bool title) {
	if (!m_pointer.Follow(m_window, title)) {
		Say("the pointer was to be a dot, and is the system's arrow: %s", SDL_GetError());
	}
}

// Options held recentres, as it does in a title for two eyes (there the host says it). On a headset that is a system of its own the flat window is a picture in the room, and the headset's software is asked
// to recentre, as its own button does: where the picture goes then is for that software to say. In a flat title Options is the title's alone.
void AppWindow::FollowRecentring(uint64_t now_us) {
	const bool by_pad  = m_events->TakeHeld(now_us); // (always: what was held in a title is not to count after it)
	const bool by_hand = m_controllers != nullptr && m_controllers->TakeHeld(now_us);
	if ((by_pad || by_hand) && !m_alone && m_input_of == InputOf::App) {
		if (m_headset != nullptr) {
			m_headset->Recentre();
			Say("Options was held: the view is recentred");
		} else if (m_is_in_room) {
			Say("Options was held: SteamVR is %s", m_steamvr.Ask("--recenter") ? "asked to recentre" : "not asked to recentre, for it still does something else");
		}
	}
	if (const auto news = m_steamvr.News(); !news.empty()) {
		Say("SteamVR's tool, %s", news.c_str());
	}
}

// Steam's menu over the window, where gamescope tells: a pad that is read directly tells us of every press all the same, and it is meant for the menu. All that is held is let go of when the menu comes.
// Where Steam draws it into our own window, on a desktop, nothing tells us but its own library, which this app does not have.
void AppWindow::FollowSteamsMenu() {
	const auto number = m_window != nullptr ? SDL_GetNumberProperty(SDL_GetWindowProperties(m_window), SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0) : 0;
	const auto is     = m_headset == nullptr ? m_gamescope.Look(static_cast<uint32_t>(number)) : InputOf::App;
	if (is != InputOf::App && m_input_of == InputOf::App) {
		m_page_events.clear();
		m_events->LetGo(m_page_events);
		for (const auto& to: m_page_events) {
			m_pages->Take(to);
		}
	}
	if (const bool steams = is == InputOf::Steam; steams != (m_input_of == InputOf::Steam)) {
		m_log.Line("%s", steams ? "Steam's menu has pads, keys and pointer" : "Steam's menu is gone");
	}
	if (is == InputOf::Steam || m_input_of == InputOf::Steam) {
		m_steams_until = NowUs() + HANDS_US; // (from when it is gone: the press that has closed it may come a little after that)
	}
	m_input_of = is;
	// A title that is played in the headset goes on while the window has the pages: it was taken off, or the player has left the app in there, or its software has ended.
	const bool away = m_headset != nullptr ? m_headset_covers : m_taken_off || (m_goes_there && m_headset_state != 0 && m_session->Status().headset && !m_data->ShowsTitle());
	m_session->Covered(m_input_of == InputOf::Steam || away);
}

// Whether SDL gives us the pads while another window has the keyboard.
void AppWindow::ListenBehind(bool is) {
	if (is != m_listens_behind) {
		m_listens_behind = is;
		SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, is ? "1" : "0");
	}
}

// Where the title's picture is, for the fingers on it. None in a headset, where nobody sees the window, none on a picture for two eyes, and none while the player only looks on.
void AppWindow::ShowPicture() {
	SdlPads::Window window;
	int             width = 0, height = 0;
	const AppState& now    = m_data->State();
	const auto      status = m_session->Status();
	if (m_headset == nullptr && m_window != nullptr && !status.agreed.eyes && now.told_player.value_or(static_cast<uint8_t>(now.player)) != 0 && SDL_GetWindowSize(m_window, &width, &height) && width > 0 && height > 0) {
		const PictureSize shown = status.figures.shown;
		const Placed      at    = FitInto(static_cast<uint32_t>(width), static_cast<uint32_t>(height), shown.width, shown.height);
		window.width            = static_cast<float>(width);
		window.height           = static_cast<float>(height);
		window.picture          = {static_cast<float>(at.x) / window.width, static_cast<float>(at.y) / window.height, static_cast<float>(at.width) / window.width, static_cast<float>(at.height) / window.height};
	}
	m_pads->Shows(window);
}

// Whose the pads, keyboard and mouse are, and what the player has set.
void AppWindow::ShareOut(uint64_t now_us) {
	const Settings& wanted = m_data->State().settings;
	const bool      front  = m_headset != nullptr ? m_focused : m_window == nullptr || m_options.hidden ? m_front : (SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS) != 0;
	const bool      ours   = front && m_input_of == InputOf::App;
	const bool      title  = m_alone && ours;
	// Behind another window only while there is a title, and for its panel, which a pad that has opened it must be able to close. On the other pages it is most likely another program's pad.
	const bool behind = wanted.pads_behind && m_input_of != InputOf::Steam && m_headset == nullptr && m_session->Status().link == LinkStep::Connected && (m_alone || m_pages->Where() == Page::Panel || m_pages->Where() == Page::PicturePanel);
	ListenBehind(m_options.hidden || m_headset != nullptr || behind); // (a hidden window is never in front, and whoever wears a headset looks at none)
	// The pads' thread hears of a press a little after this one: the one that has sent the pages away must not be the title's too.
	const auto lasts    = [now_us](bool is, uint64_t& since) {
		since = !is ? 0 : since != 0 ? since : now_us;
		return is && now_us >= since + HANDS_US;
	};
	const bool alone    = lasts(m_alone, m_alone_at);
	const bool here     = lasts(ours, m_front_at);
	const bool to_title = alone && (here || behind);
	const bool keys     = alone && here;
	if (to_title != m_to_title || keys != m_keys_to_title) {
		m_to_title      = to_title;
		m_keys_to_title = keys;
		m_pads->ToTitle(to_title, keys);
		if (m_controllers != nullptr) {
			m_controllers->ToTitle(to_title);
		}
	}

	// SDL throws the pads' presses away while another window has the keyboard, and so do we. Said, so that presses that do nothing can be told from presses that never came.
	if (m_headset == nullptr && m_alone && front != m_front_said) {
		m_front_said = front;
		Say("%s", front ? "the window is in front, and presses are the title's" : behind ? "another window is in front: the controllers go on, keyboard and mouse do not" : "another window is in front: presses are not the title's");
	}

	// The click that brings the window to the front is lost with SDL, though the pointer is seen on the button already. On the pages it counts; to a title it would be a shot.
	// (While the title is in the headset it counts as well: WantsWindow.)
	if (const bool through = !m_alone || m_headset != nullptr; (m_headset == nullptr || m_goes_there) && m_clicks_through != through) {
		m_clicks_through = through;
		SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, m_clicks_through ? "1" : "0");
	}

	ShowPicture();
	const PadsNow pads  = m_pads->Now();
	const bool    mouse = title && pads.keyboard;
	m_feed->LooksAtKeys(title && pads.pads == 0);
	if (m_window != nullptr && !m_options.hidden && m_headset == nullptr) {
		if (SDL_GetWindowRelativeMouseMode(m_window) != mouse) {
			SDL_SetWindowRelativeMouseMode(m_window, mouse);
		}
	}
	if (m_headset == nullptr) {
		FollowPointer(title);
	}
	if (const bool sleeps = !m_alone || m_options.hidden; SDL_ScreenSaverEnabled() != sleeps) { // nobody touches the PC while playing with a pad
		sleeps ? SDL_EnableScreenSaver() : SDL_DisableScreenSaver();
	}

	if (const PadSettings pads_as {.controllers = wanted.controllers, .grips = m_options.grip_haptics && !m_options.plain_vibration, .swaps = wanted.swaps_buttons, .one_trackpad = wanted.one_trackpad, .gyro = wanted.gyro, .click = wanted.click, .in_headset = m_headset != nullptr}; pads_as != m_pad_settings) {
		m_pad_settings = pads_as;
		m_pads->Set(pads_as);
	}
	// It goes on all the same, and the host hears nothing of it: so it is there again at once.
	if (const bool silent = wanted.sound == SoundAt::Tv || (wanted.mute_behind && m_headset == nullptr && !front); silent != m_silent) {
		m_silent = silent;
		m_sound->Silent(silent);
	}
	m_settings = wanted;
	if (!m_kept.Keep(wanted, now_us)) {
		Say("the settings could not be written");
	}
}

void AppWindow::Report(uint64_t now_us) {
	if (!m_log.Is() && !m_report.Is()) {
		return;
	}
	const auto status = m_session->Status();
	const auto pads   = m_pads->Now();
	const auto screen = m_screen->Figures();
	if (status.link != m_link || status.problem != m_problem) {
		if (m_link == LinkStep::Connected) {
			SayUneven(now_us, true);
			ReportPlaying(now_us);
		}
		m_link            = status.link;
		m_problem         = status.problem;
		const Error error = m_session->LastError();
		if (status.link == LinkStep::Connected) {
			Say("connected: %ux%u%s, %u pictures/s%s", status.agreed.width, status.agreed.height, status.agreed.eyes ? " for both eyes" : "",
			           status.agreed.rate / 1000, status.agreed.sound ? "" : ", no sound");
		} else {
			const bool why = status.problem != Problem::None;
			Say("%s%s%s%s%s", NameOf(status.link), why ? "; " : "", why ? NameOf(status.problem) : "", error.Any() ? ": " : "", error.Text());
		}
	}
	ReportLibrary();
	if (const auto& state = m_data->State(); state.may_pair) { // no names and no addresses: whether any was found is what has to be known
		const auto there  = static_cast<uint32_t>(std::ranges::count_if(state.systems, &SystemInfo::here));
		const auto paired = static_cast<uint32_t>(std::ranges::count_if(state.systems, &SystemInfo::paired));
		if (there != m_there || paired != m_paired) {
			m_there  = there;
			m_paired = paired;
			Say("systems: %u there, %u paired", there, paired);
		}
		if (state.pairing != m_pairing) {
			m_pairing = state.pairing;
			Say("pairing: %s", NameOf(state.pairing));
		}
	}
	if (pads != m_pads_now) {
		m_pads_now = pads;
		Say("%u pads%s%s%s%s%s%s%s", pads.pads, pads.keyboard ? ", keyboard and mouse are one" : "", pads.other_way ? ", not all in the way that was chosen" : "",
		           pads.needs_cable ? ", a DualSense without its cable" : "", pads.no_right ? ", a Steam Controller that this user may not open" : "",
		           pads.grips != 0 ? ", fine haptics on a Steam Controller's grips" : "", NameOf(pads.no_grips),
		           pads.cured ? ", a Steam Controller's grips were left switched on, and are off now" : "");
		if (pads.moves || pads.no_motion) {
			Say("the motion sensor of a pad: %s", pads.moves && !pads.no_motion ? "it was off, and is switched on for the title" : "nothing comes from it");
		}
	}
	if (screen.lost != m_lost) {
		m_lost = screen.lost;
		Say("%s was lost and is back", m_headset != nullptr ? "the headset" : "the graphics card");
	}
	if (m_headset != nullptr) {
		if (const auto name = m_headset->Name(); name != m_headset_name) {
			m_headset_name = name;
			Say("the headset: %s%s", name.empty() ? "none" : name.c_str(), m_headset->FollowsEyes() ? ", follows the eyes" : "");
		}
		if (m_worn_now != m_worn) {
			m_worn = m_worn_now;
			Say("the headset is %s", m_worn ? "worn" : "not worn");
		}
		if (m_controllers->IsThere() != m_controllers_there) {
			m_controllers_there = m_controllers->IsThere();
			Say("its controllers are %s%s", m_controllers_there ? "on: " : "off", m_controllers_there ? m_controllers->Profile().c_str() : "");
		}
	}
	if (now_us < m_report_at) {
		return;
	}
	m_report_at = std::max(m_report_at + SECOND_US, now_us);
	if (m_headset == nullptr && screen.made != m_made) {
		const bool whole = m_window != nullptr && (SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN) != 0;
		Say("the window got new images%s: %ux%u%s, pictures are shown %s", m_made == 0 ? "" : " again", screen.width, screen.height, whole ? ", the whole screen" : "", screen.showing);
		m_made = screen.made;
	}
	if (const auto nits = static_cast<uint32_t>(screen.sdr_nits + 0.5f); m_headset == nullptr && (nits != m_hdr_nits || screen.hdr != m_hdr_runs || screen.told != m_hdr_told || screen.hdr_why != m_hdr_why)) {
		m_hdr_nits = nits;
		m_hdr_runs = screen.hdr;
		m_hdr_why  = screen.hdr_why;
		m_hdr_told = screen.told;
		if (nits != 0) {
			const auto light = [](const std::optional<ScreenLight>& l) {
				std::array<char, 80> text = {"not known"};
				if (l) {
					std::snprintf(text.data(), text.size(), "%.0f, %.0f and %.4f nits", static_cast<double>(l->Peak()), static_cast<double>(l->Frame()), static_cast<double>(l->Least()));
				}
				return text;
			};
			Say("HDR: %s, SDR's white has %u nits there; its brightest, all of it at once, its darkest: %s; the title's picture is %s and keeps to: %s", screen.hdr_why, nits, light(Can().light).data(),
			    screen.hdr ? "HDR" : "SDR", light(screen.told).data());
		} else {
			Say("HDR: %s", screen.hdr_why);
		}
	}
	if (const uint64_t frames = screen.frames - std::exchange(m_frames, screen.frames); m_headset != nullptr && m_worn_now) {
		m_log.Line("the headset got %llu pictures, at %.1f Hz, said to be %.1f", static_cast<unsigned long long>(frames), screen.rate / 1000.0, screen.said_rate / 1000.0);
	}
	if (status.link == LinkStep::Connected) {
		const auto& f     = status.figures;
		const auto  sound = m_sound->Figures();
		m_log.Line("%u pictures/s of %ux%u%s, %u ms, %u Mbit/s, lost %u.%u %%; unpacked in %u us, drawn in %u; sound waits %.0f ms, %llu pieces missing",
		           f.frames_per_second, f.shown.width, f.shown.height, IsFullColour(status.agreed.codec) ? " in 4:4:4" : "", f.delay_ms, f.mbit_per_second, f.lost_per_mille / 10, f.lost_per_mille % 10, screen.decode_us,
		           screen.draw_us, static_cast<double>(sound.waiting_ms), static_cast<unsigned long long>(sound.missing));
	}
}

// What goes on at the system. No titles: only how many there are, and that one starts or ends.
void AppWindow::ReportLibrary() {
	const auto& library = m_library->Status();
	if (library.service != m_service || library.link != m_library_link) {
		m_library_link = library.link;
		if (std::exchange(m_service, library.service) != library.service || library.service == ServiceIs::There) {
			const Error error = m_library->LastError();
			Say("the library: %s%s%s", library.service == ServiceIs::Missing ? "there is no service" : NameOf(library.link), error.Any() ? ": " : "", error.Text());
		}
	}
	if (library.now.step != m_run) {
		m_run = library.now.step;
		Say("the title %s", NameOf(m_run));
	}
	if (const uint32_t ended = library.now.last ? library.now.last->run : 0; ended != std::exchange(m_ended, ended) && ended != 0) {
		Say("the last one has ended: %s", NameOf(library.now.last->why));
	}
}

void AppWindow::Sum() {
	if (m_feed == nullptr || m_sound == nullptr) { // it did not get that far
		return;
	}
	if (m_link == LinkStep::Connected) {
		SayUneven(NowUs(), true);
	}
	ReportPlaying(NowUs());
	const auto pictures = m_feed->All();
	const auto screen   = AllFigures();
	const auto sound    = m_sound != nullptr ? m_sound->Figures() : SoundFigures {};
	const auto n        = [](uint64_t v) { return static_cast<unsigned long long>(v); };
	m_log.Line("in all %llu pictures taken, %llu with holes, %llu left out; %llu shown, %llu refused; %llu frames drawn", n(pictures.taken), n(pictures.holes),
	           n(pictures.passed), n(screen.pictures), n(screen.refused), n(screen.frames));
	m_log.Line("sound: %llu pieces, %llu missing, ran dry %u times, cut %u times", n(sound.pieces), n(sound.missing), sound.dry, sound.cut);
}

} // namespace KytyLink
