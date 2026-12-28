#include "app/player/knownPicture.h"

#include <algorithm>
#include <cmath>

extern const unsigned char KNOWN_PICTURE[]; // knownPicture.bits, made by tests/known-picture.cpp
extern const size_t        KNOWN_PICTURE_BYTES;
extern const unsigned char KNOWN_PICTURE_FULL[]; // knownPictureFull.bits, the same
extern const size_t        KNOWN_PICTURE_FULL_BYTES;

namespace KytyLink::KnownPicture {

namespace {

// Right ones have 39 and more in their worst spot, 36 in full colour, those of another arithmetic half a dB less. A piece that is off by 8 steps has 30.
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

void Fill(std::span<uint8_t> plane, uint32_t width, uint32_t height, const Mix& mix, float stripes, float apart = 7.3f) {
	const auto a       = Wave(width, mix.turns_across, 0.1f);
	const auto b       = Wave(height, mix.turns_down, 0.2f);
	const auto c       = Wave(width, mix.more_across, 0.7f);
	const auto d       = Wave(height, mix.more_down, 0.4f);
	const auto fine    = Wave(width, static_cast<float>(width) / apart, 0);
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

std::vector<uint8_t> Planes(bool full) {
	std::vector<uint8_t> all(Bytes(full));
	const std::span      bytes(all);
	constexpr size_t     POINTS = size_t {WIDTH} * HEIGHT;
	Fill(bytes.first(POINTS), WIDTH, HEIGHT, {52, 3, 2, 30, 11, 7}, 14);
	const uint32_t       half    = full ? 1 : 2;
	const float          stripes = full ? 14 : 0; // (so fine that half the pixels cannot have them)
	const size_t         points  = POINTS / half / half;
	Fill(bytes.subspan(POINTS, points), WIDTH / half, HEIGHT / half, {45, 2, 1, 20, 5, 6}, stripes, 6.0f);
	Fill(bytes.subspan(POINTS + points, points), WIDTH / half, HEIGHT / half, {40, 1, 3, 25, 7, 4}, stripes, 6.0f);
	return all;
}

bool Closeness::Right() const {
	return spot >= LEAST_SPOT && std::ranges::all_of(planes, [](float db) { return db >= LEAST_PLANE; });
}

Closeness Compare(std::span<const uint8_t> seen, std::span<const uint8_t> right, bool full) {
	Closeness    close {.spot = 99};
	size_t       from  = 0;
	const size_t bytes = Bytes(full);
	for (size_t i = 0; i < close.planes.size() && seen.size() >= bytes && right.size() >= bytes; i++) {
		const uint32_t width  = i == 0 || full ? WIDTH : WIDTH / 2;
		const uint32_t height = i == 0 || full ? HEIGHT : HEIGHT / 2;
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

const PictureToShow& Coded(bool full) {
	static const std::array<std::span<const uint8_t>, 2> PACKETS = {std::span(KNOWN_PICTURE, KNOWN_PICTURE_BYTES), std::span(KNOWN_PICTURE_FULL, KNOWN_PICTURE_FULL_BYTES)};
	const auto                                           make    = [](size_t which) {
		PictureToShow picture;
		picture.facts.codec        = which != 0 ? Codec::PyroWave1Full : Codec::PyroWave1;
		picture.facts.colour       = Colour::Sdr709;
		picture.facts.coded_width  = WIDTH;
		picture.facts.coded_height = HEIGHT;
		picture.facts.flat_width   = WIDTH;
		picture.facts.flat_height  = HEIGHT;
		picture.packets            = {&PACKETS[which], 1};
		return picture;
	};
	static const std::array<PictureToShow, 2> PICTURES = {make(0), make(1)};
	return PICTURES[full ? 1 : 0];
}

} // namespace KytyLink::KnownPicture
