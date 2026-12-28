#include "app/pads/dualSense.h"

#include <algorithm>

namespace KytyLink {

namespace {

// Where things are in the report, and which bit makes the pad look at them.
constexpr size_t  USE_1 = 0, USE_2 = 1, MOTOR_HIGH = 2, MOTOR_LOW = 3, HEADPHONE_VOLUME = 4, SPEAKER_VOLUME = 5, SOUND_WAY = 7, MUTE_LIGHT = 8;
constexpr size_t  RIGHT_TRIGGER = 10, LEFT_TRIGGER = 21, SPEAKER_GAIN = 37, USE_3 = 38, PLAYER_LIGHTS = 43, LIGHT = 44;
constexpr size_t  TRIGGER_BYTES = 11;
constexpr uint8_t USE_1_MOTORS = 0x01, USE_1_NO_WAVEFORM = 0x02, USE_1_RIGHT_TRIGGER = 0x04, USE_1_LEFT_TRIGGER = 0x08;
constexpr uint8_t USE_1_HEADPHONE_VOLUME = 0x10, USE_1_SPEAKER_VOLUME = 0x20, USE_1_SOUND_WAY = 0x80;
constexpr uint8_t USE_2_MUTE_LIGHT = 0x01, USE_2_LIGHT = 0x04, USE_2_PLAYER_LIGHTS = 0x10, USE_2_SPEAKER_GAIN = 0x80;
constexpr uint8_t USE_3_NEW_MOTORS = 0x04;
constexpr uint8_t TRIGGER_FREE     = 0x05; // the effect that ends all others
constexpr uint8_t AT_ONCE          = 0x20; // the player lights, instead of slowly
constexpr uint8_t TO_HEADPHONES = 0x00, TO_SPEAKER = 0x30;
constexpr uint8_t MOST_HEADPHONES = 0x7f, MOST_SPEAKER = 0x64, SPEAKER_GAIN_6DB = 0x02;

constexpr uint8_t REPORT      = 0x01; // from the pad by the cable, 64 bytes
constexpr size_t  REPORT_SIZE = 64, REPORT_PLUGS = 54;

} // namespace

bool IsDualSense(uint16_t maker, uint16_t product) {
	return maker == 0x054c && (product == 0x0ce6 || product == 0x0df2);
}

bool DualSenseEffects::Next(uint64_t now_us, const DualSenseWish& wish, std::array<uint8_t, DUALSENSE_EFFECT>& report) {
	report            = {};
	const bool turn   = wish.motors != Motors {};
	const bool begins = turn && !m_ready;
	if (m_does.motors == Motors {} && !m_does.light && !m_does.player_lights && !m_does.mute_light) {
		m_said_at = now_us; // there was nothing to say again
	}
	const bool again = !begins && now_us >= m_said_at + AGAIN_US;
	if (!begins && !again && wish == m_does) {
		return false;
	}
	m_said_at = again ? now_us : m_said_at;
	m_ready   = turn;
	if (turn) {
		report[USE_1] = USE_1_NO_WAVEFORM;
	}
	if (begins) { // first this alone, as SDL does it
		return true;
	}
	if (turn) {
		// The old kind is twice as strong.
		const int shift    = m_new_motors ? 8 : 9;
		report[MOTOR_LOW]  = static_cast<uint8_t>(wish.motors.low >> shift);
		report[MOTOR_HIGH] = static_cast<uint8_t>(wish.motors.high >> shift);
		(m_new_motors ? report[USE_3] : report[USE_1]) |= m_new_motors ? USE_3_NEW_MOTORS : USE_1_MOTORS;
	}
	for (size_t i = 0; i < wish.triggers.size(); i++) {
		if (const auto& t = wish.triggers[i]; t != m_does.triggers[i]) {
			const size_t at = i == 0 ? LEFT_TRIGGER : RIGHT_TRIGGER;
			report[USE_1] |= i == 0 ? USE_1_LEFT_TRIGGER : USE_1_RIGHT_TRIGGER;
			if (t.size == 0) {
				report[at] = TRIGGER_FREE;
			}
			std::copy_n(t.bytes.begin(), std::min<size_t>(t.size, TRIGGER_BYTES), report.begin() + static_cast<ptrdiff_t>(at));
		}
	}
	if (wish.light != m_does.light || (again && wish.light)) {
		report[USE_2] |= USE_2_LIGHT;
		std::ranges::copy(wish.light.value_or(PlayerColour(m_player)), report.begin() + LIGHT);
	}
	if (wish.player_lights != m_does.player_lights || (again && wish.player_lights)) {
		report[USE_2] |= USE_2_PLAYER_LIGHTS;
		report[PLAYER_LIGHTS] = static_cast<uint8_t>(wish.player_lights.value_or(PlayerLights(m_player)) | AT_ONCE);
	}
	if (wish.mute_light != m_does.mute_light || (again && wish.mute_light)) {
		report[USE_2] |= USE_2_MUTE_LIGHT;
		report[MUTE_LIGHT] = static_cast<uint8_t>(wish.mute_light.value_or(MuteLight::Off));
	}
	if (wish.sound != m_does.sound) {
		const bool speaker = wish.sound == PadSoundTo::Speaker;
		report[USE_1] |= USE_1_SOUND_WAY | (speaker ? USE_1_SPEAKER_VOLUME : USE_1_HEADPHONE_VOLUME);
		report[SOUND_WAY]        = speaker ? TO_SPEAKER : TO_HEADPHONES;
		report[SPEAKER_VOLUME]   = speaker ? MOST_SPEAKER : uint8_t {0};
		report[HEADPHONE_VOLUME] = speaker ? uint8_t {0} : MOST_HEADPHONES;
		if (speaker) {
			report[USE_2] |= USE_2_SPEAKER_GAIN;
			report[SPEAKER_GAIN] = SPEAKER_GAIN_6DB;
		}
	}
	m_does = wish;
	return true;
}

std::array<uint8_t, 3> PlayerColour(int player) {
	static constexpr std::array<std::array<uint8_t, 3>, 7> COLOURS {
	    {{0, 0, 0x40}, {0x40, 0, 0}, {0, 0x40, 0}, {0x20, 0, 0x20}, {0x20, 0x10, 0}, {0, 0x10, 0x10}, {0x10, 0x10, 0x10}}};
	return COLOURS[static_cast<size_t>(std::max(player, 0)) % COLOURS.size()];
}

uint8_t PlayerLights(int player) {
	static constexpr std::array<uint8_t, 7> LIGHTS {0x04, 0x0a, 0x15, 0x1b, 0x1f, 0x11, 0x0e};
	return player < 0 ? uint8_t {0} : LIGHTS[static_cast<size_t>(player) % LIGHTS.size()];
}

std::optional<bool> HasHeadphones(std::span<const uint8_t> report) {
	if (report.size() < REPORT_SIZE || report[0] != REPORT) {
		return std::nullopt;
	}
	return (report[REPORT_PLUGS] & 0x01) != 0;
}

} // namespace KytyLink
