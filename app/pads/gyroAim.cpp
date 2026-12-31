#include "app/pads/gyroAim.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <utility>

namespace KytyLink {

namespace {

constexpr float    GRAVITY  = 9.80665f;
constexpr float    OTHER    = 0.2f;   // so much more or less than gravity, as a part of it: the hand moves the device, and up is not to be seen
constexpr uint32_t BREAK_US = 100000; // so long without a sample: nothing is known of the time between
constexpr float    RELAXED  = 1.41f;  // all of the turning counts up to 45 degrees off

float Length(const SensorValues& v) {
	return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

// To length 1. False: it has hardly any.
bool MakeUnit(SensorValues& v) {
	const float is = Length(v);
	if (!(is > 0.1f)) {
		return false;
	}
	for (float& part: v) {
		part /= is;
	}
	return true;
}

} // namespace

float PlayerTurning(const SensorValues& gyro, const SensorValues& up) {
	const float in_the_room = gyro[1] * up[1] + gyro[2] * up[2];
	return std::copysign(std::min(std::abs(in_the_room) * RELAXED, std::hypot(gyro[1], gyro[2])), in_the_room);
}

void WhereUpIs::Turns(uint32_t at_us, const SensorValues& gyro) {
	const uint32_t us = at_us - std::exchange(m_turned_at, at_us); // (the clock wraps around)
	if (!m_any || us > BREAK_US) {
		return;
	}
	// The device turns and up stays: seen from the device it is up that turns, the other way.
	const float        s = static_cast<float>(us) / 1e6f;
	const SensorValues u = m_up;
	m_up                 = {u[0] - (gyro[1] * u[2] - gyro[2] * u[1]) * s, u[1] - (gyro[2] * u[0] - gyro[0] * u[2]) * s, u[2] - (gyro[0] * u[1] - gyro[1] * u[0]) * s};
	m_any                = MakeUnit(m_up);
}

void WhereUpIs::Accelerates(uint32_t at_us, const SensorValues& acceleration) {
	const uint32_t us = at_us - std::exchange(m_accelerated_at, at_us);
	if (us > BREAK_US) {
		m_any = false;
	}
	const float s  = static_cast<float>(us) / 1e6f;
	const float is = Length(acceleration);
	if (!(std::abs(is / GRAVITY - 1) <= OTHER)) {
		m_without_s += s;
		m_any    = m_any && m_seen_s >= SURE_S && m_without_s < LOST_S;
		m_seen_s = m_any ? m_seen_s : 0;
		return;
	}
	m_without_s        = 0;
	const bool goes_on  = std::exchange(m_any, true);
	m_seen_s           = goes_on ? std::min(m_seen_s + s, PULL_S) : 0;
	const float part   = goes_on && m_seen_s > 0 ? s / m_seen_s : 1; // (at first the mean of all)
	for (size_t i = 0; i < m_up.size(); i++) {
		m_up[i] += (acceleration[i] / is - m_up[i]) * part;
	}
	if (!MakeUnit(m_up)) { // it was turned over and nobody said so
		m_any    = false;
		m_seen_s = 0;
	}
}

std::optional<int> HeldDegrees(const std::optional<SensorValues>& up) {
	if (!up || std::hypot((*up)[1], (*up)[2]) < 0.5f) {
		return std::nullopt;
	}
	return static_cast<int>(std::lround(std::atan2(-(*up)[2], (*up)[1]) * 180 / std::numbers::pi_v<float>));
}

} // namespace KytyLink
