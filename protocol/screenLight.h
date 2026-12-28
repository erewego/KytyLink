#ifndef KYTYLINK_PROTOCOL_SCREENLIGHT_H_
#define KYTYLINK_PROTOCOL_SCREENLIGHT_H_

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

// How bright and how dark an HDR screen goes. The app says it of its own (greeting.h), and the title keeps to that; the host says what the title was given last
// (agreement.h), and the app's screen is told so.
namespace KytyLink {

// In ten-thousandths of a nit.
struct ScreenLight {
	uint32_t peak  = 0; // a small bright place
	uint32_t frame = 0; // the whole screen at once
	uint32_t least = 0; // the darkest that is not off

	[[nodiscard]] float Peak() const { return static_cast<float>(peak) / 10000.0f; }
	[[nodiscard]] float Frame() const { return static_cast<float>(frame) / 10000.0f; }
	[[nodiscard]] float Least() const { return static_cast<float>(least) / 10000.0f; }

	bool operator==(const ScreenLight&) const = default;
};
inline constexpr size_t SCREEN_LIGHT_BYTES = 12;

// The limits of the console's own "Adjust HDR": 100 to 10,000 nits, the whole screen no brighter than a part of it, and black no brighter than one nit.
constexpr bool IsRight(const ScreenLight& l) {
	constexpr uint32_t NIT = 10000;
	return l.peak >= 100 * NIT && l.peak <= 10000 * NIT && l.frame >= 100 * NIT && l.frame <= l.peak && l.least <= NIT;
}

// None: what the system says cannot be, or it is no number.
inline std::optional<ScreenLight> LightOfNits(float peak, float frame, float least) {
	const auto part = [](float nits) { return nits >= 0.0f && nits <= 10000.0f ? static_cast<uint32_t>(std::lround(static_cast<double>(nits) * 10000.0)) : UINT32_MAX; }; // (what is no number is not)
	const ScreenLight light {part(peak), part(frame), part(least)};
	return IsRight(light) ? std::optional(light) : std::nullopt;
}

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_SCREENLIGHT_H_
