#include "app/player/knownPicture.h"

#include <algorithm>
#include <cmath>

extern const unsigned char KNOWN_PICTURE[]; // knownPicture.bits, made by tests/known-picture.cpp
extern const size_t        KNOWN_PICTURE_BYTES;

namespace KytyLink::KnownPicture {

namespace {

// Right ones have 39 and more in their worst spot, those of another arithmetic half a dB less. A piece that is off by 8 steps has 30.
constexpr float LEAST_PLANE = 36;
constexpr float LEAST_SPOT  = 32;

constexpr uint32_t SPOT = 32;

std::vector<float> Wave(uint32_t count, float turns, float from) {
	std::vector<float> wave(count);
	for (uint32_t i = 0; i < count; i++) {
		wave[i] = std::sin(6.2831853f * (turns * (static_cast<float>(i) + 0.5f) / static_cast<float>(count) + from));
	}
	return wave;
}

// Two waves, each one across times one down.
struct Mix {
	float first        = 0; // how strong
	float turns_across = 0;
	float turns_down   = 0;
	float second       = 0;
	float more_across  = 0;
	float more_down    = 0;
};

void Fill(std::span<uint8_t> plane, uint32_t width, uint32_t height, const Mix& mix, float stripes) {
	const auto a       = Wave(width, mix.turns_across, 0.1f);
	const auto b       = Wave(height, mix.turns_down, 0.2f);
	const auto c       = Wave(width, mix.more_across, 0.7f);
	const auto d       = Wave(height, mix.more_down, 0.4f);
	const auto fine    = Wave(width, static_cast<float>(width) / 7.3f, 0);
	const auto fading  = Wave(height, 1.5f, 0.5f);
	for (uint32_t y = 0; y < height; y++) {
		const float down   = mix.first * b[y];
		const float more   = mix.second * d[y];
		const float strong = y > height / 3 * 2 ? stripes * std::max(-fading[y], 0.0f) : 0.0f;
		uint8_t*    row    = &plane[size_t {y} * width];
		for (uint32_t x = 0; x < width; x++) {
			row[x] = static_cast<uint8_t>(std::clamp(128.5f + down * a[x] + more * c[x] + strong * fine[x], 0.0f, 255.0f));
		}
	}
}

float Decibel(uint64_t sum, double points) {
	return sum == 0 ? 99.0f : static_cast<float>(std::min(99.0, 10.0 * std::log10(255.0 * 255.0 * points / static_cast<double>(sum))));
}

} // namespace

std::vector<uint8_t> Planes() {
	std::vector<uint8_t> all(BYTES);
	const std::span      bytes(all);
	constexpr size_t     POINTS = size_t {WIDTH} * HEIGHT;
	Fill(bytes.first(POINTS), WIDTH, HEIGHT, {52, 3, 2, 30, 11, 7}, 14);
	Fill(bytes.subspan(POINTS, POINTS / 4), WIDTH / 2, HEIGHT / 2, {45, 2, 1, 20, 5, 6}, 0);
	Fill(bytes.subspan(POINTS / 4 * 5, POINTS / 4), WIDTH / 2, HEIGHT / 2, {40, 1, 3, 25, 7, 4}, 0);
	return all;
}

bool Closeness::Right() const {
	return spot >= LEAST_SPOT && std::ranges::all_of(planes, [](float db) { return db >= LEAST_PLANE; });
}

Closeness Compare(std::span<const uint8_t> seen, std::span<const uint8_t> right) {
	Closeness close {.spot = 99};
	size_t    from = 0;
	for (size_t i = 0; i < close.planes.size() && seen.size() >= BYTES && right.size() >= BYTES; i++) {
		const uint32_t width  = i == 0 ? WIDTH : WIDTH / 2;
		const uint32_t height = i == 0 ? HEIGHT : HEIGHT / 2;
		uint64_t       all    = 0;
		for (uint32_t top = 0; top < height; top += SPOT) {
			for (uint32_t left = 0; left < width; left += SPOT) {
				uint32_t sum = 0;
				for (uint32_t y = top; y < top + SPOT; y++) {
					const size_t row = from + size_t {y} * width + left;
					for (uint32_t x = 0; x < SPOT; x++) {
						const int off = int {seen[row + x]} - int {right[row + x]};
						sum += static_cast<uint32_t>(off * off);
					}
				}
				all += sum;
				close.spot = std::min(close.spot, Decibel(sum, double {SPOT} * SPOT));
			}
		}
		close.planes[i] = Decibel(all, double {1} * width * height);
		from += size_t {width} * height;
	}
	return close;
}

const PictureToShow& Coded() {
	static const std::span<const uint8_t> PACKET(KNOWN_PICTURE, KNOWN_PICTURE_BYTES);
	static const PictureToShow            PICTURE = [] {
		PictureToShow picture;
		picture.facts.codec        = Codec::PyroWave1;
		picture.facts.colour       = Colour::Sdr709;
		picture.facts.coded_width  = WIDTH;
		picture.facts.coded_height = HEIGHT;
		picture.facts.flat_width   = WIDTH;
		picture.facts.flat_height  = HEIGHT;
		picture.packets            = {&PACKET, 1};
		return picture;
	}();
	return PICTURE;
}

} // namespace KytyLink::KnownPicture
