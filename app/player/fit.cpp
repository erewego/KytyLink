#include "app/player/fit.h"

#include "protocol/pictureFacts.h"

#include <algorithm>
#include <cmath>

namespace KytyLink {

namespace {

struct Spot {
	float middle; // in pixels of the source
	float scale;  // so many of its pixels for one of the screen, 1 at least
};

// `at` is 0 to 1 over the whole.
float InSource(const Axis& axis, float at) {
	const size_t count = axis.places.size() / 2;
	const float  place = std::clamp(at * static_cast<float>(count) - 0.5f, 0.0f, static_cast<float>(count - 1));
	const size_t low   = std::min(static_cast<size_t>(place), count - 1);
	const size_t high  = std::min(low + 1, count - 1);
	const auto   a     = static_cast<float>(TablePlace(axis.places, low));
	const auto   b     = static_cast<float>(TablePlace(axis.places, high));
	return (a + (b - a) * (place - static_cast<float>(low))) / 65535.0f * static_cast<float>(axis.source);
}

Spot SpotOf(const Axis& axis, uint32_t pixel) {
	if (axis.places.empty()) { // (in this order it is exact for as many pixels as there are)
		const double scale = static_cast<double>(axis.source) / axis.screen;
		return {static_cast<float>((pixel + 0.5) * axis.source / axis.screen), std::max(static_cast<float>(scale), 1.0f)};
	}
	const auto  screen = static_cast<float>(axis.screen);
	const float wide   = InSource(axis, static_cast<float>(pixel + 1) / screen) - InSource(axis, static_cast<float>(pixel) / screen);
	return {InSource(axis, (static_cast<float>(pixel) + 0.5f) / screen), std::max(std::fabs(wide), 1.0f)};
}

float CatmullRom(float x) {
	x = std::fabs(x);
	if (x < 1.0f) {
		return (1.5f * x - 2.5f) * x * x + 1.0f;
	}
	return x < 2.0f ? ((-0.5f * x + 2.5f) * x - 4.0f) * x + 2.0f : 0.0f;
}

} // namespace

Placed FitInto(uint32_t area_width, uint32_t area_height, uint32_t shape_width, uint32_t shape_height) {
	if (area_width == 0 || area_height == 0 || shape_width == 0 || shape_height == 0) {
		return {};
	}
	const uint64_t by_width = uint64_t {area_width} * shape_height; // both times shape_width * height
	const uint64_t by_height = uint64_t {area_height} * shape_width;
	Placed         at {0, 0, area_width, area_height};
	if (by_width < by_height) {
		at.height = std::max(static_cast<uint32_t>((by_width + shape_width / 2) / shape_width), 1u);
	} else {
		at.width = std::max(static_cast<uint32_t>((by_height + shape_height / 2) / shape_height), 1u);
	}
	at.x = static_cast<int32_t>((area_width - at.width) / 2);
	at.y = static_cast<int32_t>((area_height - at.height) / 2);
	return at;
}

uint32_t FilterTaps(const Axis& axis) {
	float widest = 1.0f;
	for (uint32_t i = 0; i < axis.screen && !axis.places.empty(); i++) {
		widest = std::max(widest, SpotOf(axis, i).scale);
	}
	if (axis.places.empty() && axis.screen != 0) {
		widest = std::max(static_cast<float>(axis.source) / static_cast<float>(axis.screen), 1.0f);
	}
	return static_cast<uint32_t>(std::min(std::ceil(widest * 4.0f - 0.001f), static_cast<float>(MOST_TAPS)));
}

void MakeFilter(const Axis& axis, uint32_t taps, std::span<float> out) {
	if (taps == 0 || out.size() < FilterRoom(axis, taps)) {
		return;
	}
	for (uint32_t i = 0; i < axis.screen; i++) {
		const auto  to    = out.subspan(size_t {i} * (taps + 1), taps + 1);
		const Spot  spot  = SpotOf(axis, i);
		const float scale = std::min(spot.scale, static_cast<float>(taps) / 4.0f);
		// Of the pixels whose middle is less than 2 * scale away, the first; the middle of pixel k is at k + 0.5.
		const float first = std::ceil(spot.middle - 2.0f * scale - 0.5f);
		float       sum   = 0;
		for (uint32_t k = 0; k < taps; k++) {
			to[k + 1] = CatmullRom((first + static_cast<float>(k) + 0.5f - spot.middle) / scale);
			sum += to[k + 1];
		}
		to[0] = first;
		for (uint32_t k = 0; k < taps; k++) {
			to[k + 1] /= sum;
		}
	}
}

} // namespace KytyLink
