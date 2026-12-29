// The strip that says which picture this is (protocol/frameMark.h), drawn and read again without a graphics card: other sizes, noise, a haze, other levels, and what must not be
// taken for one. What PyroWave leaves of it with few bytes was looked at on a card (docs/FRAME-MARKS.md of the emulator).
#include "protocol/frameMark.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

using namespace KytyLink;

namespace {

#define CHECK(CONDITION) ((CONDITION) ? void() : (std::printf("%s:%d: %s\n", __FILE__, __LINE__, #CONDITION), std::exit(1)))

struct Picture {
	uint32_t           width = 0, height = 0;
	std::vector<float> light;

	Picture(uint32_t w, uint32_t h, float with): width(w), height(h), light(size_t {w} * h, with) {}
	void Fill(const MarkPlace::Area& a, float with) {
		CHECK(a.x + a.width <= width && a.y + a.height <= height && a.width != 0 && a.height != 0);
		for (uint32_t y = a.y; y < a.y + a.height; y++) {
			std::fill_n(light.begin() + static_cast<ptrdiff_t>(size_t {y} * width + a.x), a.width, with);
		}
	}
	void Mark(const PictureMark& mark, uint32_t bar_us, float black = 0, float white = 1, uint32_t across = MARK_ACROSS) {
		const MarkPlace place {width, height, across};
		Fill(place.Whole(), black);
		std::array<MarkPlace::Area, MARK_AREAS> areas;
		for (size_t i = 0, count = MarkBlocks(place, mark, areas); i < count; i++) {
			Fill(areas[i], white);
		}
		Fill(MarkBar(place, bar_us), white);
	}
	// Each pixel the mean of all that falls on it.
	[[nodiscard]] Picture Smaller(uint32_t w, uint32_t h) const {
		Picture    to(w, h, 0);
		const auto part = [](uint32_t i, uint32_t of, uint32_t from) { return static_cast<double>(i) * from / of; };
		for (uint32_t y = 0; y < h; y++) {
			for (uint32_t x = 0; x < w; x++) {
				const double x0 = part(x, w, width), x1 = part(x + 1, w, width), y0 = part(y, h, height), y1 = part(y + 1, h, height);
				double       sum = 0;
				for (auto j = static_cast<uint32_t>(y0); j < y1; j++) {
					for (auto i = static_cast<uint32_t>(x0); i < x1; i++) {
						sum += static_cast<double>(light[size_t {j} * width + i]) * (std::min(x1, i + 1.0) - std::max(x0, double(i))) * (std::min(y1, j + 1.0) - std::max(y0, double(j)));
					}
				}
				to.light[size_t {y} * w + x] = static_cast<float>(sum / ((x1 - x0) * (y1 - y0)));
			}
		}
		return to;
	}
	void Haze() { // three pixels each way, twice
		for (int i = 0; i < 2; i++) {
			const auto from = light;
			for (uint32_t y = 0; y < height; y++) {
				for (uint32_t x = 0; x < width; x++) {
					float sum = 0;
					for (int j = -1; j <= 1; j++) {
						for (int k = -1; k <= 1; k++) {
							const auto at = [](uint32_t v, int d, uint32_t most) { return static_cast<uint32_t>(std::clamp(static_cast<int>(v) + d, 0, static_cast<int>(most) - 1)); };
							sum += from[size_t {at(y, j, height)} * width + at(x, k, width)];
						}
					}
					light[size_t {y} * width + x] = sum / 9;
				}
			}
		}
	}
	void Noise(std::mt19937& random, float most) {
		std::uniform_real_distribution<float> by(-most, most);
		for (float& l: light) {
			l += by(random);
		}
	}
	[[nodiscard]] MarkSeen Read(bool wide, uint32_t across = MARK_ACROSS, bool strip_alone = false) const {
		const MarkPlace      place {width, height, across};
		const auto           a   = place.Whole();
		const size_t         one = wide ? 2 : 1;
		std::vector<uint8_t> bytes;
		for (uint32_t y = 0; y < a.y + a.height; y++) {
			for (uint32_t x = strip_alone ? a.x : 0; x < (strip_alone ? a.x + a.width : width); x++) {
				const float    l     = std::clamp(light[size_t {y} * width + x], 0.0f, 1.0f);
				const uint16_t value = static_cast<uint16_t>(std::lround(l * (wide ? 65535.0f : 255.0f)));
				bytes.push_back(static_cast<uint8_t>(value & 0xffu));
				if (wide) {
					bytes.push_back(static_cast<uint8_t>(value >> 8u));
				}
			}
		}
		return ReadFrameMark(place, {bytes.data() + (strip_alone ? 0 : a.x * one), (strip_alone ? a.width : width) * one, wide});
	}
};

PictureMark Any(std::mt19937& random) {
	const bool generated = random() % 2 != 0;
	return {.generated = generated, .frame = static_cast<uint32_t>(random() % (1u << MARK_FRAME_BITS)), .before = static_cast<uint8_t>(generated ? 1 + random() % 15 : 0),
	        .phase = static_cast<uint8_t>(generated ? random() % 256 : 0), .shown = static_cast<uint8_t>(random() % 256), .at_us = static_cast<uint32_t>(random())};
}

void AsItWasDrawn() {
	std::mt19937 random(1);
	struct Size {
		uint32_t width, height;
	};
	for (const Size size: {Size {3840, 2160}, Size {2560, 1440}, Size {1920, 1080}, Size {1366, 768}, Size {1280, 720}, Size {3440, 1440}, Size {1280, 960}, Size {2560, 1600}}) {
		for (int i = 0; i < 12; i++) {
			const auto mark = Any(random);
			Picture    p(size.width, size.height, 0.5f);
			p.Noise(random, 0.5f);
			p.Mark(mark, mark.at_us);
			for (const bool wide: {false, true}) {
				const auto seen = p.Read(wide, MARK_ACROSS, i % 2 == 0);
				CHECK(seen.what == MarkSeen::What::Mark && seen.mark == mark && seen.worst > 0.8f);
				CHECK(seen.bar && std::abs(seen.bar_at - MarkBarAt(mark.at_us)) < 0.12f && std::abs(seen.bar_wide - MARK_BAR) < 0.3f); // (it lies on whole pixels)
			}
		}
	}
}

// As a stream has it: smaller, washed out, with noise, and in HDR with a white far below 1.
void WhatIsLeftOfIt() {
	std::mt19937 random(2);
	struct Way {
		uint32_t width, height;
		float    white, noise;
	};
	for (const Way way: {Way {1280, 720, 1, 0.2f}, Way {1920, 1080, 1, 0.2f}, Way {1600, 900, 0.58f, 0.1f}, Way {1280, 720, 0.58f, 0.1f}}) {
		for (int i = 0; i < 6; i++) {
			const auto mark = Any(random);
			Picture    p(3840, 2160, 0.7f);
			p.Mark(mark, mark.at_us, 0, way.white);
			auto small = p.Smaller(way.width, way.height);
			small.Haze();
			small.Noise(random, way.noise);
			const auto seen = small.Read(true);
			CHECK(seen.what == MarkSeen::What::Mark && seen.mark == mark);
			CHECK(seen.bar && std::abs(seen.bar_at - MarkBarAt(mark.at_us)) < 0.2f);
		}
	}
}

// Halfway between two of the title's pictures is one bar; both pictures laid over each other are a wide one or two.
void TheBar() {
	const uint32_t from = 200000, to = from + 33333;
	CHECK(MarkBarAt(to) - MarkBarAt(from) > 0.9f && MarkBarAt(MARK_BAR_US) == MARK_BAR_FROM && MarkBarAt(MARK_BAR_US - 1) < MARK_BAR_TO);
	Picture moved(1280, 720, 0), a(1280, 720, 0), b(1280, 720, 0);
	moved.Mark({}, (from + to) / 2);
	a.Mark({}, from);
	b.Mark({}, to);
	const auto right = moved.Read(false), first = a.Read(false), second = b.Read(false);
	const auto phase = [&](const MarkSeen& s) { return (s.bar_at - first.bar_at) / (second.bar_at - first.bar_at); };
	CHECK(std::abs(phase(right) - 0.5f) < 0.1f && right.bar_wide < 2.3f);
	for (size_t i = 0; i < a.light.size(); i++) {
		a.light[i] = (a.light[i] + b.light[i]) / 2;
	}
	CHECK(a.Read(false).bar_wide > 2.7f);
}

void NoStrip() {
	std::mt19937 random(3);
	for (const float light: {0.0f, 0.5f, 1.0f}) {
		CHECK(Picture(1280, 720, light).Read(false).what == MarkSeen::What::Nothing);
	}
	int marks = 0;
	for (int i = 0; i < 300; i++) { // noise that has the beginning
		const auto mark = Any(random);
		Picture    p(1280, 720, 0);
		p.Mark(mark, 0);
		const MarkPlace place {1280, 720};
		for (int n = 0; n < 1 + i % 8; n++) { // some blocks are others
			p.Fill(place.Cells(static_cast<float>(3 + random() % 44), static_cast<float>(random() % 2), 1, 1), static_cast<float>(random() % 2));
		}
		const auto seen = p.Read(false);
		CHECK(seen.what != MarkSeen::What::Nothing);
		marks += seen.what == MarkSeen::What::Mark && !(seen.mark == mark) ? 1 : 0;
	}
	CHECK(marks == 0);
	Picture covered(1280, 720, 0);
	covered.Mark(Any(random), 0);
	covered.Fill({500, 0, 200, 20}, 0.8f);
	CHECK(covered.Read(false).what == MarkSeen::What::Broken);
	CHECK(!(MarkPlace {320, 180}.Fits()) && Picture(320, 180, 0).Read(false).what == MarkSeen::What::Nothing && !(MarkPlace {4000, 500}.Fits()));
}

} // namespace

int main() {
	AsItWasDrawn();
	WhatIsLeftOfIt();
	TheBar();
	NoStrip();
	std::printf("frame_mark_tests: ok\n");
	return 0;
}
