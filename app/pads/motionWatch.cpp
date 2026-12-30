#include "app/pads/motionWatch.h"

#include "app/pads/whichPads.h"

#include <SDL3/SDL_hidapi.h>

#include <algorithm>
#include <utility>

namespace KytyLink {

void MotionWatch::Heard(const std::array<float, 3>& values) {
	if (std::ranges::any_of(values, [](float v) { return v != 0; })) {
		m_moved = true;
	} else {
		m_zeros++;
	}
}

void MotionWatch::Restart() {
	m_moved = false;
	m_moves = false;
	m_zeros = 0;
	m_tries = 0;
	m_since = 0;
}

MotionWatch::Wish MotionWatch::Next(uint64_t now_us, bool can, Need need) {
	if (std::exchange(m_moved, false)) {
		m_moves  = true;
		m_silent = false;
		m_zeros  = 0;
		m_tries  = 0;
		m_since  = 0;
	} else if (m_zeros != 0 && m_since == 0) {
		m_since = now_us;
	}
	const bool off = m_since != 0 && m_zeros >= ZEROS && now_us >= m_since + OFF_US;
	if (off && std::exchange(m_moves, false)) { // somebody has switched it off, and has it as he wants it
		m_ours = false;
	}
	if (!can) {
		m_silent = m_silent || (off && now_us >= m_since + SILENT_US);
		return Wish::Nothing;
	}
	if (need == Need::None) {
		return std::exchange(m_ours, false) ? Wish::Off : Wish::Nothing;
	}
	if (need == Need::Later || !off || now_us < m_again_at) {
		return Wish::Nothing;
	}
	m_silent   = m_silent || m_tries >= TRIES;
	m_again_at = now_us + (m_silent ? LATER_US : AGAIN_US);
	m_tries++;
	m_ours = true;
	return Wish::On;
}

bool HasMotionSwitch(uint16_t maker, uint16_t product) {
	constexpr uint16_t DECK = 0x1205;
	return maker == VALVE && product == DECK;
}

std::array<uint8_t, MOTION_REPORT> MotionReport(bool on) {
	constexpr uint8_t SET_SETTINGS = 0x87, IMU_MODE = 0x30, RAW_ACCEL = 0x08, RAW_GYRO = 0x10;
	// The number of the report, what it is, how many bytes follow, and one setting: its number and its value, the low byte first.
	return {0, SET_SETTINGS, 3, IMU_MODE, static_cast<uint8_t>(on ? RAW_ACCEL | RAW_GYRO : 0), 0};
}

bool SystemMotionSwitch::Send(const std::string& path, uint16_t maker, uint16_t product, const std::array<uint8_t, MOTION_REPORT>& report) {
#ifdef __ANDROID__ // (there a second one that opens it may take it from SDL: gripSounds.cpp)
	return path.empty() && maker == product && report.empty();
#else
	SDL_hid_device* device = path.empty() ? nullptr : SDL_hid_open_path(path.c_str());
	if (device == nullptr) {
		return false;
	}
	// Since SDL has looked the path can have become another device's.
	const SDL_hid_device_info* is   = SDL_hid_get_device_info(device);
	const bool                 sent = is != nullptr && is->vendor_id == maker && is->product_id == product && SDL_hid_send_feature_report(device, report.data(), report.size()) >= 0;
	SDL_hid_close(device);
	return sent;
#endif
}

} // namespace KytyLink
