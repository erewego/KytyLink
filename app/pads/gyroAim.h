#ifndef KYTYLINK_APP_PADS_GYROAIM_H_
#define KYTYLINK_APP_PADS_GYROAIM_H_

#include <array>
#include <cstdint>
#include <optional>

namespace KytyLink {

// The motion of a Steam Deck, for a title that was made for a controller.
//
// A title takes a pad's y axis for turning to the left and right: a controller is held about level, and y points up out of it. A Deck has the same axes for one that lies on its back, but it is held upright. There y points out of
// the screen at the player, and turning around it is turning a steering wheel.
//
// SDL's axes: x to the right, y out of the screen, z from the screen's upper edge to its lower one. Radians a second, and m/s2: at rest that points up.
using SensorValues = std::array<float, 3>;

// A quarter turn around x, always the same one, for turning and acceleration alike: a Deck that stands upright is a controller that lies flat. It is as if the sensor were built in otherwise, so whoever puts both together finds
// nothing wrong. Pitch is around x and stays what it is.
[[nodiscard]] constexpr SensorValues QuarterTurn(const SensorValues& v) {
	return {v[0], -v[2], v[1]};
}

// Turning to the left and right by gravity, after Jibb Smart's "player space". `up`: which way that is for the device, of length 1.
//
// The direction is the one in the room: what of the turning is around `up`. How fast is what the hands do, whichever way the device leans meanwhile: all of the turning around y and z, as long as its axis is within 45 degrees of
// `up`, and less and less beyond that. Pitch has no part in it.
[[nodiscard]] float PlayerTurning(const SensorValues& gyro, const SensorValues& up);

// Which way up is for a device, by gravity, and between that by its gyro: the acceleration alone trembles with the hand.
//
// It is not sure of it in the first moment, and not when the device is shaken so long that the gyro alone would have to say it. Times in, no clock.
class WhereUpIs {
public:
	static constexpr float SURE_S = 0.1f; // of nothing but gravity, until it is sure
	static constexpr float LOST_S = 0.5f; // without, until it is not any more
	static constexpr float PULL_S = 1;    // over so long gravity corrects the gyro

	// What the sensors say, each with its own time by the pad's clock.
	void Turns(uint32_t at_us, const SensorValues& gyro);
	void Accelerates(uint32_t at_us, const SensorValues& acceleration);

	[[nodiscard]] std::optional<SensorValues> Up() const { return m_any && m_seen_s >= SURE_S ? std::optional(m_up) : std::nullopt; }

private:
	SensorValues m_up             = {};
	bool         m_any            = false; // m_up is something
	float        m_seen_s         = 0;     // so long it has seen gravity, up to PULL_S
	float        m_without_s      = 0;
	uint32_t     m_turned_at      = 0;
	uint32_t     m_accelerated_at = 0;
};

// At what angle it is held, in degrees: 0, it lies on its back; 90, it stands upright; 180, the screen is down, as above somebody who lies. None: on its side, or it is not sure.
[[nodiscard]] std::optional<int> HeldDegrees(const std::optional<SensorValues>& up);

} // namespace KytyLink

#endif // KYTYLINK_APP_PADS_GYROAIM_H_
