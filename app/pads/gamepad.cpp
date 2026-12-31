#include "app/pads/gamepad.h"

#include "app/pads/padEvents.h"

#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <cstdlib>
#include <new>

namespace KytyLink {

namespace {

// The protocol's numbers are SDL's.
static_assert(static_cast<int>(PadButton::South) == SDL_GAMEPAD_BUTTON_SOUTH && static_cast<int>(PadButton::Guide) == SDL_GAMEPAD_BUTTON_GUIDE &&
              static_cast<int>(PadButton::LeftShoulder) == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER && static_cast<int>(PadButton::Right) == SDL_GAMEPAD_BUTTON_DPAD_RIGHT &&
              static_cast<int>(PadButton::Touchpad) == SDL_GAMEPAD_BUTTON_TOUCHPAD && static_cast<int>(PadButton::Misc6) == SDL_GAMEPAD_BUTTON_MISC6 &&
              SDL_GAMEPAD_BUTTON_COUNT <= PAD_BUTTONS);

constexpr uint16_t NEW_MOTORS_FIRMWARE = 0x0224;
constexpr uint16_t EDGE                = 0x0df2;
constexpr int      PULLED              = 20000; // (well over the middle, which SDL says of a trigger that has not said anything yet)
constexpr int      STEERS              = 11000; // (the pages take a stick for held until it is just above this)

uint16_t Place(float x) {
	return static_cast<uint16_t>(std::clamp(x, 0.0f, 1.0f) * 65535.0f + 0.5f);
}

} // namespace

// What a pad holds already when it is opened, and what it has said before that, is no press now. So it is read here, before SDL makes a gamepad's events of it: reports wait in the
// system while nobody reads them, and those of a Steam Deck's own pad SDL would take for new ones.
std::unique_ptr<Gamepad> Gamepad::Open(SDL_JoystickID id) {
	SDL_Joystick* before = SDL_OpenJoystick(id);
	if (before != nullptr) {
		SDL_UpdateJoysticks();
	}
	SDL_Gamepad* pad = SDL_OpenGamepad(id);
	if (before != nullptr) {
		SDL_CloseJoystick(before); // (the gamepad has it open too)
	}
	std::unique_ptr<Gamepad> made(pad != nullptr ? new (std::nothrow) Gamepad(pad, id) : nullptr);
	if (made == nullptr && pad != nullptr) {
		SDL_CloseGamepad(pad);
	}
	return made;
}

Gamepad::Gamepad(SDL_Gamepad* pad, SDL_JoystickID id): m_pad(pad), m_id(id), m_surfaces(SDL_GetNumGamepadTouchpads(pad)) {
	const PadSeen what = Seen();
	m_deck             = what.way == PadWay::Direct && HasMotionSwitch(what.maker, what.product);
	// A report that changes nothing shows whether SDL can send it one: another driver than its own cannot.
	static constexpr std::array<uint8_t, DUALSENSE_EFFECT> NOTHING = {};
	if (what.way == PadWay::Direct && KytyLink::IsDualSense(what.maker, what.product) &&
	    SDL_SendGamepadEffect(m_pad, NOTHING.data(), static_cast<int>(NOTHING.size()))) {
		m_dualsense.emplace(what.product == EDGE || SDL_GetGamepadFirmwareVersion(m_pad) >= NEW_MOTORS_FIRMWARE, SDL_GetGamepadPlayerIndex(m_pad));
	}
}

Gamepad::~Gamepad() {
	SDL_CloseGamepad(m_pad);
}

PadSeen Gamepad::Seen() const {
	PadSeen seen {.maker = SDL_GetGamepadVendor(m_pad), .product = SDL_GetGamepadProduct(m_pad)};
	if (SDL_GetGamepadSteamHandle(m_pad) != 0 || (seen.maker == VALVE && seen.product == STEAM_VIRTUAL_PAD)) {
		seen.way = PadWay::SteamInput;
	}
	return seen;
}

PadIdentity Gamepad::Identity() const {
	PadIdentity   who  = {};
	const PadSeen seen = Seen();
	const char*   text = SDL_GetGamepadSerial(m_pad);
	text               = text != nullptr && *text != '\0' ? text : SDL_GetGamepadPath(m_pad);
	if (text == nullptr) {
		text = SDL_GetGamepadName(m_pad);
	}
	SDL_snprintf(who.data(), who.size(), "%d %04x:%04x %s", static_cast<int>(seen.way), seen.maker, seen.product, text != nullptr ? text : "");
	return who;
}

const char* Gamepad::Path() const {
	const char* path = SDL_GetGamepadPath(m_pad);
	return path != nullptr ? path : "";
}

PadDescription Gamepad::Describe(uint8_t number, bool playing) {
	m_tells_motion = playing ? m_tells_motion : !HasSilentMotion();
	const PadSeen          seen = Seen();
	const SDL_PropertiesID has  = SDL_GetGamepadProperties(m_pad);
	const char*            name = SDL_GetGamepadName(m_pad);
	PadDescription         d {.pad = number, .maker = seen.maker, .product = seen.product, .type = static_cast<uint16_t>(SDL_GetGamepadType(m_pad)), .way = seen.way};
	SDL_utf8strlcpy(d.name.data(), name != nullptr ? name : "", d.name.size());
	const auto can = [&](uint32_t what, bool it_can) { d.can |= it_can ? what : 0; };
	m_surfaces     = SDL_GetNumGamepadTouchpads(m_pad);
	can(PAD_TOUCHPAD, m_surfaces > 0);
	can(PAD_GYRO, SDL_GamepadHasSensor(m_pad, SDL_SENSOR_GYRO) && SDL_GamepadHasSensor(m_pad, SDL_SENSOR_ACCEL) && m_tells_motion);
	can(PAD_BATTERY, Battery().has_value());
	can(PAD_MOTORS | PAD_HAPTICS, SDL_GetBooleanProperty(has, SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false) || IsDualSense());
	can(PAD_LIGHT_BAR, SDL_GetBooleanProperty(has, SDL_PROP_GAMEPAD_CAP_RGB_LED_BOOLEAN, false) || IsDualSense());
	can(PAD_TRIGGER_EFFECTS | PAD_PLAYER_LIGHTS | PAD_MUTE_LIGHT, IsDualSense());
	return d;
}

void Gamepad::ListenToMotion(bool listen) {
	if (listen != m_listens) {
		m_listens = listen;
		m_motion_watch.Restart();
		m_up = {};
		for (const SDL_SensorType sensor: {SDL_SENSOR_GYRO, SDL_SENSOR_ACCEL}) {
			if (SDL_GamepadHasSensor(m_pad, sensor)) {
				SDL_SetGamepadSensorEnabled(m_pad, sensor, listen);
			}
		}
	}
}

void Gamepad::FollowMotion(uint64_t now_us, MotionWatch::Need need, MotionSwitch& by, PadForTitle& to) {
	const PadSeen what = Seen();
	const auto    wish = m_motion_watch.Next(now_us, what.way == PadWay::Direct && HasMotionSwitch(what.maker, what.product), need);
	if (wish != MotionWatch::Wish::Nothing) {
		by.Send(Path(), what.maker, what.product, MotionReport(wish == MotionWatch::Wish::On)); // (whether it did anything is seen by what comes)
	}
	if (!m_motion_watch.Moves()) { // no motion is something else than a pad that is held still in space
		to.NoMotion();
	}
}

void Gamepad::Take(const PadEvent& e, PadForTitle& to) {
	switch (e.kind) {
		case PadEvent::Kind::Button:
			// With two of them each half of a title's one can be pressed.
			if (const auto b = static_cast<PadButton>(e.code); HasTrackpads() && (b == PadButton::Touchpad || b == PadButton::Misc2)) {
				if (const auto click = ClickOf(e)) {
					m_clicked[click->right ? 1 : 0] = click->down;
					to.Button(PadButton::Touchpad, m_clicked[0] || m_clicked[1]);
				}
			} else {
				to.Button(Meant(b), e.down);
			}
			break;
		case PadEvent::Kind::Touch:
			// Two of them side by side, one for each thumb, are the two halves of a title's one.
			if (m_surfaces < 2 || (m_one_trackpad && HasTrackpads() && e.code == 0)) {
				to.Touch(e.finger, e.down, Place(e.x), Place(e.y));
			} else if (e.finger == 0 && e.code < 2 && !(m_one_trackpad && HasTrackpads())) {
				to.Touch(e.code, e.down, Place((static_cast<float>(e.code) + e.x) / 2), Place(e.y));
			}
			break;
		case PadEvent::Kind::Gyro:
			m_motion.at_us = static_cast<uint32_t>(e.at_us);
			m_motion.gyro  = {e.x, e.y, e.z};
			if (m_deck) {
				m_up.Turns(m_motion.at_us, m_motion.gyro);
				m_motion.gyro = AsAimed(m_motion.gyro);
			}
			m_turned.Takes(m_motion);
			m_motion.gyro = m_turned.Mean();
			Moved({e.x, e.y, e.z}, to);
			break;
		case PadEvent::Kind::Acceleration:
			m_motion.at_us        = static_cast<uint32_t>(e.at_us);
			m_motion.acceleration = {e.x, e.y, e.z};
			if (m_deck) {
				m_up.Accelerates(m_motion.at_us, m_motion.acceleration);
				m_motion.acceleration = m_gyro == GyroAim::Roll ? m_motion.acceleration : QuarterTurn(m_motion.acceleration);
			}
			Moved({e.x, e.y, e.z}, to);
			break;
		default: break;
	}
}

// SDL has the left one's as "touchpad" and the right one's as "misc2" (the Deck, and Valve's controller of 2026).
std::optional<Gamepad::Click> Gamepad::ClickOf(const PadEvent& e) const {
	const auto b     = static_cast<PadButton>(e.code);
	const bool right = b == PadButton::Misc2;
	if (e.kind != PadEvent::Kind::Button || (!right && b != PadButton::Touchpad) || !HasTrackpads() || (right && m_one_trackpad)) {
		return std::nullopt;
	}
	return Click {.right = right, .down = e.down};
}

void Gamepad::OneTrackpad(bool is, PadForTitle& to) {
	if (is == m_one_trackpad) {
		return;
	}
	m_one_trackpad = is;
	if (HasTrackpads()) {
		m_clicked = {};
		to.Button(PadButton::Touchpad, false);
		to.Touch(0, false, 0, 0);
		to.Touch(1, false, 0, 0);
	}
}

SensorValues Gamepad::AsAimed(const SensorValues& gyro) const {
	if (m_gyro == GyroAim::Roll) {
		return gyro;
	}
	SensorValues as = QuarterTurn(gyro);
	if (const auto up = m_gyro == GyroAim::Player ? m_up.Up() : std::nullopt) {
		as[1] = PlayerTurning(gyro, *up);
	}
	return as;
}

void Gamepad::Moved(const std::array<float, 3>& values, PadForTitle& to) {
	m_motion_watch.Heard(values);
	if (m_motion_watch.Moves()) {
		to.Moved(m_motion);
	}
}

void Gamepad::LookAtButtons(PadForTitle& to) {
	for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++) {
		Take({.kind = PadEvent::Kind::Button, .down = SDL_GetGamepadButton(m_pad, static_cast<SDL_GamepadButton>(b)), .code = static_cast<uint16_t>(b)}, to);
	}
}

bool Gamepad::IsPressed(bool steers) const {
	const auto axis = [&](SDL_GamepadAxis a) { return std::abs(int {SDL_GetGamepadAxis(m_pad, a)}); };
	for (int b = 0; b < SDL_GAMEPAD_BUTTON_MISC3; b++) { // (from there on Valve's pads have a finger on a stick or on a grip)
		if (SDL_GetGamepadButton(m_pad, static_cast<SDL_GamepadButton>(b))) {
			return true;
		}
	}
	return axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > PULLED || axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > PULLED ||
	       (steers && std::max(axis(SDL_GAMEPAD_AXIS_LEFTX), axis(SDL_GAMEPAD_AXIS_LEFTY)) > STEERS);
}

void Gamepad::LookAtAll(PadForTitle& to) {
	LookAtButtons(to);
	for (int surface = 0; surface < m_surfaces; surface++) {
		for (int finger = 0; finger < SDL_GetNumGamepadTouchpadFingers(m_pad, surface); finger++) {
			PadEvent e {.kind = PadEvent::Kind::Touch, .finger = static_cast<uint8_t>(finger), .code = static_cast<uint16_t>(surface)};
			if (SDL_GetGamepadTouchpadFinger(m_pad, surface, finger, &e.down, &e.x, &e.y, nullptr)) {
				Take(e, to);
			}
		}
	}
}

void Gamepad::Look(PadForTitle& to) {
	m_turned.Next(); // what came of the sensor until now is in the state that is told next
	const auto axis = [&](SDL_GamepadAxis a) { return SDL_GetGamepadAxis(m_pad, a); };
	const auto pull = [&](SDL_GamepadAxis a) { return static_cast<uint16_t>(std::max<Sint16>(axis(a), 0)); };
	to.Sticks({axis(SDL_GAMEPAD_AXIS_LEFTX), axis(SDL_GAMEPAD_AXIS_LEFTY), axis(SDL_GAMEPAD_AXIS_RIGHTX), axis(SDL_GAMEPAD_AXIS_RIGHTY)});
	to.Triggers({pull(SDL_GAMEPAD_AXIS_LEFT_TRIGGER), pull(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)});
}

std::optional<PadState::Battery> Gamepad::Battery() const {
	int  percent = -1;
	auto state   = SDL_GetGamepadPowerInfo(m_pad, &percent);
	return BatteryOf(state, percent);
}

std::optional<PadState::Battery> BatteryOf(SDL_PowerState state, int percent) {
	if (state != SDL_POWERSTATE_ON_BATTERY && state != SDL_POWERSTATE_CHARGING && state != SDL_POWERSTATE_CHARGED) {
		return std::nullopt;
	}
	return PadState::Battery {.percent = static_cast<uint8_t>(std::clamp(percent, 0, 100)), .charging = state == SDL_POWERSTATE_CHARGING};
}

void Gamepad::Do(uint64_t now_us, const PadEffects& effects, bool waveform, PadSoundTo sound) {
	const Motors motors = MotorsFor(effects, !waveform);
	if (m_dualsense) {
		std::array<uint8_t, DUALSENSE_EFFECT> report;
		const DualSenseWish                   wish {motors, effects.triggers, effects.light, effects.player_lights, effects.mute_light, sound};
		while (m_dualsense->Next(now_us, wish, report)) {
			SDL_SendGamepadEffect(m_pad, report.data(), static_cast<int>(report.size()));
		}
		return;
	}
	if (motors != m_turns || (motors != Motors {} && now_us >= m_turned_at + AGAIN_US)) {
		m_turns     = motors;
		m_turned_at = now_us;
		SDL_RumbleGamepad(m_pad, motors.low, motors.high, TURN_MS);
	}
	if (effects.light != m_light) {
		m_light         = effects.light;
		const auto rgb = m_light.value_or(PlayerColour(SDL_GetGamepadPlayerIndex(m_pad)));
		SDL_SetGamepadLED(m_pad, rgb[0], rgb[1], rgb[2]);
	}
}

} // namespace KytyLink
