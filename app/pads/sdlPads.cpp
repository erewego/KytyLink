#include "app/pads/sdlPads.h"

#include "transport/sleeper.h"

#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_thread.h>
#include <SDL3/SDL_version.h>

#include <algorithm>
#include <utility>

namespace KytyLink {

// An older one, from a folder that was given for it (FETCHCONTENT_SOURCE_DIR_SDL3), builds just as well, and then a Steam Controller of 2026 has no gyro when Steam runs beside the app.
static_assert(SDL_VERSION_ATLEAST(3, 4, 22), "SDL is older than cmake/sdl3.cmake says");

void SdlPads::BeforeSdl() {
	// (over what Steam has put into the environment)
	SDL_SetHintWithPriority(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES, "", SDL_HINT_OVERRIDE);
	SDL_SetHintWithPriority(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, "", SDL_HINT_OVERRIDE);
	// SDL leaves out the pads that Steam makes unless Steam has started the app. On a Steam Frame its controllers are nothing else, and which of them count IsUsed says.
	// (It reads this from the environment alone; what is said there already stays, so "0" turns it off.)
	SDL_setenv_unsafe("SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD", "1", 0);
}

bool SdlPads::Begin(PadsLink& link, Error& error) {
	if ((SDL_WasInit(SDL_INIT_GAMEPAD) & SDL_INIT_GAMEPAD) == 0 || !m_events.Begin()) {
		error.Set("No gamepads");
		return false;
	}
	m_link = &link;
	m_end  = false;
	m_sounds.Begin(); // (without sound the pads do all the rest)
	m_thread = SDL_CreateThread(Run, "pads", this);
	if (m_thread == nullptr) {
		error.Set("No thread");
		End();
		return false;
	}
	return true;
}

void SdlPads::End() {
	m_end = true;
	if (m_thread != nullptr) {
		SDL_WaitThread(std::exchange(m_thread, nullptr), nullptr);
	}
	m_sounds.End();
	m_events.End();
}

void SdlPads::Set(const PadSettings& settings) {
	const std::lock_guard lock(m_mutex);
	m_wanted = settings;
}

PadsNow SdlPads::Now() {
	const std::lock_guard lock(m_mutex);
	return m_now;
}

void SdlPads::Shows(const Window& window) {
	const std::lock_guard lock(m_mutex);
	m_window_wanted = window;
}

int SdlPads::Run(void* self) {
	static_cast<SdlPads*>(self)->Work();
	return 0;
}

void SdlPads::Work() {
	Sleeper sleeper;
	m_look_at = 0;
	for (uint64_t now = NowUs(); !m_end;) {
		Tick(now);
		now = sleeper.Until(now + (m_connection != 0 ? TICK_US : REST_US));
	}
	for (uint8_t i = 0; i < MAX_PADS; i++) {
		if (m_seats[i].pad != nullptr) {
			Leave(i);
		}
	}
	LeaveKeyboard();
	m_grips.End();
	m_clicks.End();
	m_known      = {};
	m_connection = 0;
}

void SdlPads::Tick(uint64_t now_us) {
	bool look  = now_us >= m_look_at;
	bool swaps = false; // from now on otherwise
	{
		const std::lock_guard lock(m_mutex);
		look       = look || m_wanted.controllers != m_settings.controllers || m_wanted.in_headset != m_settings.in_headset;
		swaps      = m_wanted.swaps != m_settings.swaps;
		m_settings = m_wanted;
		m_window   = m_window_wanted;
	}
	FollowConnection();
	// The window's loop does this too, but it stands still while the window is moved.
	SDL_UpdateGamepads();
	bool       lost   = false;
	const auto events = m_events.Take(lost);
	look              = look || lost || std::ranges::any_of(events, [](const PadEvent& e) { return e.kind == PadEvent::Kind::PadsChanged; });
	if ((m_waits && IsPressed()) || std::ranges::any_of(events, [&](const PadEvent& e) { return e.kind == PadEvent::Kind::Button && e.code < SDL_GAMEPAD_BUTTON_MISC3 && Find(e.pad) != nullptr; })) {
		m_pressed_at = now_us;
	}
	look = look || (m_waits && now_us >= m_pressed_at + QUIET_US);
	if (!m_shows && !m_only_virtual && now_us >= m_rights_at) {
		m_rights_at = now_us + RIGHTS_US;
		m_no_right  = MayNotOpenSteamPad(m_listed, m_devices);
	}
	if (look) {
		m_look_at = now_us + LOOK_US;
		Look(now_us);
	}
	m_shows     = m_to_title;
	m_keys_show = m_keys_to_title;
	for (Seat& seat: m_seats) {
		seat.title.ToTitle(m_shows);
	}
	m_keyboard.ToTitle(m_keys_show);
	if (!m_shows || lost || m_seats[m_fingers_on].pad == nullptr) { // (of the events that are missing one may be a finger that went up)
		m_fingers.LetGo(m_seats[m_fingers_on].title);
	}
	for (Seat& seat: m_seats) {
		if (seat.pad != nullptr) {
			seat.pad->Swap(m_settings.swaps);
			seat.pad->OneTrackpad(m_settings.one_trackpad, seat.title);
			seat.pad->GyroIs(m_settings.gyro);
		}
	}
	Hear(events);
	m_fingers.Tick(now_us, m_seats[m_fingers_on].title);
	for (uint8_t i = 0; i < MAX_PADS; i++) {
		if (m_seats[i].pad != nullptr) {
			if (lost || swaps) {
				m_seats[i].pad->LookAtAll(m_seats[i].title);
			}
			Serve(i, now_us);
		}
	}
	ServeKeyboard(now_us);
}

void SdlPads::Look(uint64_t now_us) {
	int             n   = 0;
	SDL_JoystickID* ids = SDL_GetGamepads(&n);
	const auto      end      = ids + (ids != nullptr ? std::max(n, 0) : 0);
	const auto      all      = std::span<const SDL_JoystickID>(ids, m_only_virtual ? std::remove_if(ids, end, [](SDL_JoystickID id) { return !SDL_IsJoystickVirtual(id); }) : end);
	const auto      is_there = [&](SDL_JoystickID id) { return std::ranges::find(all, id) != all.end(); };
	for (uint8_t i = 0; i < MAX_PADS; i++) {
		if (m_seats[i].pad != nullptr && (!m_seats[i].pad->IsThere() || !is_there(m_seats[i].pad->Id()))) {
			Leave(i);
		}
	}
	for (Known& k: m_known) {
		k = is_there(k.id) ? k : Known {};
	}
	// SDL says only of an open pad whether Steam has made it: each one is opened once for that.
	std::array<std::unique_ptr<Gamepad>, std::tuple_size_v<decltype(m_known)>> open;
	for (const SDL_JoystickID id: all) {
		const auto known = std::ranges::find(m_known, id, &Known::id);
		const auto free  = std::ranges::find(m_known, SDL_JoystickID {0}, &Known::id);
		if (known != m_known.end()) {
			if (const Seat* seat = Find(id); seat != nullptr) { // Steam may say later what a pad is
				known->what = seat->pad->Seen();
			}
		} else if (free != m_known.end()) {
			if (auto pad = Gamepad::Open(id); pad != nullptr) {
				*free                                             = {id, pad->Seen()};
				open[static_cast<size_t>(free - m_known.begin())] = std::move(pad);
			}
		}
	}
	SDL_free(ids);

	std::array<PadSeen, std::tuple_size_v<decltype(m_known)>> seen;
	std::array<size_t, seen.size()>                           which = {};
	size_t                                                    count = 0;
	for (size_t i = 0; i < m_known.size(); i++) {
		if (m_known[i].id != 0) {
			which[count]  = i;
			seen[count++] = m_known[i].what;
		}
	}
	const PadWay chosen = m_settings.controllers == Controllers::Direct ? PadWay::Direct : PadWay::SteamInput;
	const auto   used   = [&](size_t i) { return IsUsed(i, std::span(seen).first(count), chosen, m_settings.in_headset ? Nameless::Never : m_from_steam ? Nameless::Full : Nameless::Alone); };
	// One pad that is there twice, directly and as Steam makes it: the other one of the two takes over when nothing has been pressed for a moment. So a press ends on the pad that it began on, and is
	// never a second one. No other way tells them apart: the new one says what is held when it likes (SDL's driver for a Steam Deck only when another button changes), and nothing says "let go".
	// (Not when a headset takes its controllers over: both would be heard.)
	bool goes  = false;
	bool comes = false;
	for (size_t i = 0; i < count; i++) {
		const bool sits = Find(m_known[which[i]].id) != nullptr;
		goes            = goes || (sits && !used(i));
		comes           = comes || (!sits && used(i));
	}
	m_waits = goes && comes && !m_settings.in_headset && (now_us < m_pressed_at + QUIET_US || IsPressed());
	for (size_t i = 0; i < count && !m_waits; i++) { // first those that go, so that their numbers are free
		const Seat* seat = Find(m_known[which[i]].id);
		if (seat != nullptr && !used(i)) {
			Leave(static_cast<uint8_t>(seat - m_seats.data()));
		}
	}
	for (size_t i = 0; i < count && !m_waits; i++) {
		const SDL_JoystickID id = m_known[which[i]].id;
		if (used(i) && Find(id) == nullptr && std::ranges::any_of(m_seats, [](const Seat& s) { return s.pad == nullptr; })) {
			Sit(open[which[i]] != nullptr ? std::move(open[which[i]]) : Gamepad::Open(id));
		}
	}
	for (uint8_t i = 0; i < MAX_PADS; i++) {
		if (Seat& seat = m_seats[i]; seat.pad != nullptr) {
			seat.is = seat.pad->Describe(i, m_shows && m_connection != 0);
			// To a host a pad without one has none, whatever is said of its state. Not before a finger was on the screen: Kyty makes the View button of such a pad the touch pad's press, and that ends with it.
			if (m_screen_used) {
				seat.is.can |= PAD_TOUCHPAD;
			}
			seat.title.Has(seat.pad->Battery());
		}
	}
	Say(chosen);
}

void SdlPads::Say(PadWay chosen) {
	PadsNow now;
	now.no_right = m_no_right;
	now.cured    = m_mark->HasCured();
	for (uint8_t i = 0; i < MAX_PADS; i++) {
		const Seat& seat = m_seats[i];
		if (seat.pad != nullptr) {
			now.grips += m_grips.Can(i) ? 1 : 0;
			now.no_grips = now.no_grips != GripFault::None ? now.no_grips : m_grips.Failed(i);
			now.pads++;
			now.moves       = now.moves || seat.pad->HasMotionSwitchedOn();
			now.no_motion   = now.no_motion || seat.pad->HasSilentMotion();
			now.other_way   = now.other_way || (!m_waits && seat.is.way != chosen);
			if (const PadSeen what = seat.pad->Seen(); what.maker == VALVE) {
				now.steam_pad = now.steam_pad || what.way == PadWay::Direct;
				now.trackpads = now.trackpads || seat.pad->HasTrackpads();
				now.clicks    = now.clicks || (seat.pad->HasTrackpads() && what.way == PadWay::Direct && ClickTicks::Can(what.maker, what.product));
				now.deck      = now.deck || seat.pad->IsDeck();
				now.no_right  = false;
			}
			now.needs_cable = now.needs_cable || (seat.pad->IsDualSense() && seat.pad->IsWireless());
		}
	}
	now.keyboard = m_keyboard_number.has_value();
	const std::lock_guard lock(m_mutex);
	m_now = now;
}

SdlPads::Seat* SdlPads::Find(SDL_JoystickID id) {
	const auto at = std::ranges::find_if(m_seats, [id](const Seat& s) { return s.pad != nullptr && s.pad->Id() == id; });
	return at != m_seats.end() ? &*at : nullptr;
}

void SdlPads::Sit(std::unique_ptr<Gamepad> pad) {
	if (pad == nullptr) {
		return;
	}
	LeaveKeyboard();
	const uint8_t number = m_numbers.Take(pad->Identity());
	if (number < MAX_PADS) {
		m_seats[number]     = {};
		m_seats[number].pad = std::move(pad);
		m_seats[number].pad->Swap(m_settings.swaps);
		m_seats[number].pad->LookAtButtons(m_seats[number].title); // (it is not the title's yet: what is held now is nothing to it until it is pressed anew)
		m_seats[number].pad->Look(m_seats[number].title);
	}
}

bool SdlPads::IsPressed() const {
	return std::ranges::any_of(m_seats, [&](const Seat& s) { return s.pad != nullptr && s.pad->IsPressed(!m_shows); });
}

void SdlPads::Leave(uint8_t number) {
	Seat& seat = m_seats[number];
	if (seat.pad->IsThere()) {
		seat.pad->FollowMotion(NowUs(), MotionWatch::Need::None, *m_motion_switch, seat.title);
		seat.pad->Do(NowUs(), {}, false, PadSoundTo::AsItIs);
	}
	m_sounds.Set(number, {});
	m_grips.Set(number, {});
	m_clicks.Gone(number);
	if (seat.told) {
		m_link->Gone(number);
	}
	seat = {};
	m_numbers.Free(number);
}

void SdlPads::LeaveKeyboard() {
	m_keyboard.LetGo();
	if (const auto number = std::exchange(m_keyboard_number, std::nullopt)) {
		if (m_seats[*number].told) {
			m_link->Gone(*number);
		}
		m_seats[*number] = {};
		m_numbers.Free(*number);
	}
}

void SdlPads::Hear(std::span<const PadEvent> events) {
	using Kind       = PadEvent::Kind;
	const bool alone = std::ranges::none_of(m_seats, [](const Seat& s) { return s.pad != nullptr; });
	for (const PadEvent& e: events) {
		switch (e.kind) {
			case Kind::Button:
			case Kind::Touch:
			case Kind::Gyro:
			case Kind::Acceleration:
				if (Seat* seat = Find(e.pad); seat != nullptr) {
					m_pressed_last = e.kind == Kind::Button && e.down ? static_cast<uint8_t>(seat - m_seats.data()) : m_pressed_last;
					seat->pad->Take(e, seat->title);
					if (const auto click = seat->pad->ClickOf(e); click && m_shows && m_connection != 0 && m_settings.click != 0) {
						if (const PadSeen what = seat->pad->Seen(); what.way == PadWay::Direct && ClickTicks::Can(what.maker, what.product)) {
							m_clicks.Tick(static_cast<uint8_t>(seat - m_seats.data()), seat->pad->Id(), {seat->pad->Path(), what.maker, what.product}, ClickTicks::Report(click->right, click->down, m_settings.click));
						}
					}
				}
				break;
			case Kind::Key:
				if (const auto key = static_cast<SDL_Scancode>(e.code); KeyboardPad::IsPanelKey(key)) {
					m_chord = m_chord || (e.down && m_keys_show);
				} else if (alone) {
					m_keyboard.Key(key, e.down);
				}
				break;
			case Kind::Finger: HearFinger(static_cast<ScreenFingers::Phase>(e.code), e.pad, e.x, e.y); break;
			case Kind::MouseButton:
				if (alone) {
					m_keyboard.MouseButton(static_cast<uint8_t>(e.code), e.down);
				} else {
					HearMouse(e);
				}
				break;
			case Kind::MouseMoved:
				if (alone) {
					m_keyboard.MouseMoved(e.x, e.y);
				} else {
					HearMouse(e);
				}
				break;
			case Kind::SoundsChanged: m_sounds.DevicesChanged(); break;
			case Kind::PadsChanged: break;
		}
	}
}

void SdlPads::HearMouse(const PadEvent& e) {
	using Is          = FingerMouse::Is;
	using Phase       = ScreenFingers::Phase;
	const bool  moved = e.kind == PadEvent::Kind::MouseMoved;
	const float x     = (moved ? e.at_x : e.x) / std::max(m_window.width, 1.0f);
	const float y     = (moved ? e.at_y : e.y) / std::max(m_window.height, 1.0f);
	const Is    is    = moved ? m_finger_mouse.Moved(x, y, e.down, e.at_us) : m_finger_mouse.Button(e.code == SDL_BUTTON_LEFT, e.down, x, y, e.at_us);
	if (is != Is::Mouse) {
		HearFinger(is == Is::Begins ? Phase::Down : is == Is::Moves ? Phase::Moves : is == Is::Ends ? Phase::Up : Phase::Gone, 1, x, y);
	}
}

void SdlPads::HearFinger(ScreenFingers::Phase phase, uint32_t finger, float x, float y) {
	if (phase == ScreenFingers::Phase::Down && !std::exchange(m_screen_used, true)) {
		m_look_at = 0; // the pads can do more now
	}
	if (!m_shows) {
		return;
	}
	if (phase == ScreenFingers::Phase::Down && !m_fingers.IsUsed()) { // all fingers are the same pad's
		const auto first = std::ranges::find_if(m_seats, [](const Seat& s) { return s.pad != nullptr; });
		m_fingers_on     = m_seats[m_pressed_last].pad != nullptr || first == m_seats.end() ? m_pressed_last : static_cast<uint8_t>(first - m_seats.begin());
	}
	if (Seat& seat = m_seats[m_fingers_on]; seat.pad != nullptr) {
		m_fingers.Take(phase, finger, x, y, m_window.picture, NowUs(), seat.title);
	}
}

void SdlPads::FollowConnection() {
	const uint32_t connection = m_link->Connection();
	if (connection == m_connection) {
		return;
	}
	m_connection = connection;
	m_fingers.LetGo(m_seats[m_fingers_on].title);
	for (Seat& seat: m_seats) {
		seat.told.reset();
		seat.sent.reset();
		seat.title.Restart();
		seat.effects = {};
	}
	LeaveKeyboard();
	for (uint8_t i = 0; i < MAX_PADS; i++) {
		m_sounds.Silent(i, PadSound::Waveform);
		m_sounds.Silent(i, PadSound::Speaker);
		m_grips.Silent(i);
	}
}

void SdlPads::Tell(uint8_t number, const PadDescription& what, const PadState& state) {
	Seat& seat = m_seats[number];
	if (m_connection == 0) {
		return;
	}
	if (seat.told != what) {
		m_link->Describe(what);
		seat.told = what;
	}
	if (seat.sent != state) {
		m_link->State(number, state);
		seat.sent = state;
	}
}

void SdlPads::Serve(uint8_t number, uint64_t now_us) {
	Seat&      seat      = m_seats[number];
	const bool connected = m_connection != 0;
	seat.pad->ListenToMotion(connected);
	seat.pad->FollowMotion(now_us, !connected ? MotionWatch::Need::None : m_shows ? MotionWatch::Need::Now : MotionWatch::Need::Later, *m_motion_switch, seat.title);
	seat.pad->Look(seat.title);
	if (seat.pad->IsDeck()) {
		m_held_at = seat.pad->HeldAt().value_or(NOT_HELD);
	}
	if (seat.title.TakeChord()) {
		m_chord = true;
	}

	// The grips are there for as long as there is a connection; nothing is sent to them before the title has something for them, but for a controller that was left switched on (GripMark).
	GripSounds::Wish wish;
	if (const PadSeen what = seat.pad->Seen(); what.way == PadWay::Direct) {
		wish = {.pad = seat.pad->Id(), .maker = what.maker, .product = what.product, .path = seat.pad->Path(), .plays = connected && m_settings.grips};
	}
	m_grips.Set(number, wish);
	const bool           grips = m_grips.Can(number);
	const PadSounds::Has has   = m_sounds.Of(number);
	PadDescription       is  = seat.is;
	const auto               can = [&](uint32_t what, bool it_can) { is.can = it_can ? is.can | what : is.can & ~what; };
	can(PAD_SPEAKER, has.sound);
	can(PAD_WAVEFORM, has.sound || grips);
	can(PAD_HEADPHONES, has.sound && has.headphones);
	can(PAD_MICROPHONE, has.microphone && m_settings.microphone);
	can(PAD_HAPTICS, (is.can & PAD_HAPTICS) != 0 && !has.sound && !grips); // it gets the waveform instead
	Tell(number, is, seat.title.State());

	// The microphone: while the title listens, the player allows it, and the title is what the player sees.
	const bool listen = connected && m_shows && (is.can & PAD_MICROPHONE) != 0 && m_link->ListensTo(number);
	const bool cable  = seat.pad->IsDualSense() && !seat.pad->IsWireless();
	m_sounds.Set(number, cable ? PadSounds::Wish {.pad = seat.pad->Id(), .play = connected, .listen = listen} : PadSounds::Wish {});
	std::array<uint8_t, MAX_PAD_SOUND_BYTES> heard;
	constexpr size_t                         HEARD = size_t {PAD_MICROPHONE_FORMAT.frames} * PAD_MICROPHONE_FORMAT.channels * 2;
	while (listen && m_sounds.Hear(number, heard)) {
		m_link->Heard(number, PAD_MICROPHONE_FORMAT, std::span<const uint8_t>(heard).first(HEARD));
	}

	// What comes back.
	m_link->TakeEffects(number, seat.effects);
	PadEffects effects = seat.effects;
	if (!m_shows) { // the lights may stay
		effects.low_motor = effects.high_motor = 0;
		effects.haptics                        = {};
		effects.triggers                       = {};
	}
	for (const PadSound what: {PadSound::Waveform, PadSound::Speaker}) {
		for (PadSoundPiece piece; m_link->TakeSound(number, what, now_us, piece);) {
			if (!grips) {
				m_sounds.Play(number, what, now_us, piece.format, piece.bytes);
			} else if (m_shows && what == PadSound::Waveform) {
				m_grips.Play(number, now_us, piece.format, piece.bytes);
			}
		}
	}
	if (!m_shows) {
		m_sounds.Silent(number, PadSound::Waveform);
		m_grips.Silent(number);
	}
	if (m_grips.Plays(number)) { // one of the two ways at a time: the controller's own vibration comes when the sound is over
		effects.low_motor = effects.high_motor = 0;
	}
	const bool plays = connected && has.sound;
	seat.pad->Do(now_us, effects, has.sound || grips, !plays ? PadSoundTo::AsItIs : has.headphones ? PadSoundTo::Headphones : PadSoundTo::Speaker);
}

void SdlPads::ServeKeyboard(uint64_t now_us) {
	m_keyboard.Tick(now_us);
	if (!m_keyboard.Used() || m_connection == 0) {
		return;
	}
	if (!m_keyboard_number) {
		static constexpr PadIdentity WHO {"keyboard"};
		m_keyboard_number = m_numbers.Take(WHO); // there is one: it is alone
		Say(m_settings.controllers == Controllers::Direct ? PadWay::Direct : PadWay::SteamInput);
	}
	PadDescription is {.pad = *m_keyboard_number, .type = SDL_GAMEPAD_TYPE_STANDARD, .way = PadWay::Direct};
	SDL_strlcpy(is.name.data(), "Keyboard and mouse", is.name.size());
	Tell(*m_keyboard_number, is, m_keyboard.Pad().State());
}

} // namespace KytyLink
