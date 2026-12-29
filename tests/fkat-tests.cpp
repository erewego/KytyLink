// The strip that says which picture this is, and the bar that shows whether all of it is one (protocol/fkat.h), drawn and read again without a graphics card: other sizes, noise, a haze,
// other levels, pictures put together from two, and what must not be taken for one or for a tear. What PyroWave leaves with few bytes: fkat-sizes.cpp.
#include "protocol/fkat.h"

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
	void Fill(const FkatPlace::Area& a, float with) {
		CHECK(a.x + a.width <= width && a.y + a.height <= height && a.width != 0 && a.height != 0);
		for (uint32_t y = a.y; y < a.y + a.height; y++) {
			std::fill_n(light.begin() + static_cast<ptrdiff_t>(size_t {y} * width + a.x), a.width, with);
		}
	}
	void Mark(const FkatMark& mark, uint32_t bar_us, float black = 0, float white = 1, uint32_t across = FKAT_ACROSS) {
		const FkatPlace place {width, height, across};
		Fill(place.Whole(), black);
		std::array<FkatPlace::Area, FKAT_AREAS> areas;
		for (size_t i = 0, count = FkatBlocks(place, mark, areas); i < count; i++) {
			Fill(areas[i], white);
		}
		Fill(FkatBar(place, bar_us), white);
		Edge(mark, black, white, across);
	}
	void Edge(const FkatMark& mark, float black = 0, float white = 1, uint32_t across = FKAT_ACROSS) {
		const FkatPlace place {width, height, across};
		Fill(place.Edge(), black);
		std::array<FkatPlace::Area, FKAT_EDGE_AREAS> areas;
		for (size_t i = 0, count = FkatEdgeBlocks(place, mark, areas); i < count; i++) {
			Fill(areas[i], white);
		}
		const auto c = FkatColour(mark.shown);
		Fill(place.EdgeColour(), black + (white - black) * (0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]));
	}
	// From this height on, a part of the whole, it is the other one, of the same size.
	void Below(float from, const Picture& other) {
		const auto row = static_cast<ptrdiff_t>(std::lround(from * static_cast<float>(height))) * width;
		std::copy(other.light.begin() + row, other.light.end(), light.begin() + row);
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
	[[nodiscard]] FkatSeen Read(bool wide, uint32_t across = FKAT_ACROSS, bool strip_alone = false) const {
		const FkatPlace      place {width, height, across};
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
		return ReadFkat(place, {bytes.data() + (strip_alone ? 0 : a.x * one), (strip_alone ? a.width : width) * one, wide});
	}
	[[nodiscard]] FkatEdge ReadEdge(bool wide, bool with_strip = true) const {
		const FkatPlace      place {width, height};
		const auto           a = place.Edge();
		std::vector<uint8_t> bytes;
		CHECK(a.x == 0 && a.y == 0 && a.height == height);
		for (uint32_t y = 0; y < a.height; y++) {
			for (uint32_t x = 0; x < a.width; x++) {
				const float    l     = std::clamp(light[size_t {y} * width + x], 0.0f, 1.0f);
				const uint16_t value = static_cast<uint16_t>(std::lround(l * (wide ? 65535.0f : 255.0f)));
				bytes.push_back(static_cast<uint8_t>(value & 0xffu));
				if (wide) {
					bytes.push_back(static_cast<uint8_t>(value >> 8u));
				}
			}
		}
		return ReadFkatEdge(place, {bytes.data(), size_t {a.width} * (wide ? 2 : 1), wide}, with_strip ? Read(wide) : FkatSeen {});
	}
};

FkatMark Any(std::mt19937& random) {
	const bool generated = random() % 2 != 0;
	return {.generated = generated, .frame = static_cast<uint32_t>(random() % (1u << FKAT_FRAME_BITS)), .before = static_cast<uint8_t>(generated ? 1 + random() % 15 : 0),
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
				const auto seen = p.Read(wide, FKAT_ACROSS, i % 2 == 0);
				CHECK(seen.what == FkatSeen::What::Read && seen.mark == mark && seen.worst > 0.8f);
				CHECK(seen.bar && std::abs(seen.bar_at - FkatBarAt(mark.at_us)) < 0.12f && std::abs(seen.bar_wide - FKAT_BAR) < 0.3f); // (it lies on whole pixels)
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
			CHECK(seen.what == FkatSeen::What::Read && seen.mark == mark);
			CHECK(seen.bar && std::abs(seen.bar_at - FkatBarAt(mark.at_us)) < 0.2f);
		}
	}
}

// Halfway between two of the title's pictures is one bar; both pictures laid over each other are a wide one or two.
void TheBar() {
	const uint32_t from = 200000, to = from + 33333;
	CHECK(FkatBarAt(to) - FkatBarAt(from) > 0.9f && FkatBarAt(FKAT_BAR_US) == FKAT_BAR_FROM && FkatBarAt(FKAT_BAR_US - 1) < FKAT_BAR_TO);
	Picture moved(1280, 720, 0), a(1280, 720, 0), b(1280, 720, 0);
	moved.Mark({}, (from + to) / 2);
	a.Mark({}, from);
	b.Mark({}, to);
	const auto right = moved.Read(false), first = a.Read(false), second = b.Read(false);
	const auto phase = [&](const FkatSeen& s) { return (s.bar_at - first.bar_at) / (second.bar_at - first.bar_at); };
	CHECK(std::abs(phase(right) - 0.5f) < 0.1f && right.bar_wide < 2.3f);
	for (size_t i = 0; i < a.light.size(); i++) {
		a.light[i] = (a.light[i] + b.light[i]) / 2;
	}
	CHECK(a.Read(false).bar_wide > 2.7f);
}

void NoStrip() {
	std::mt19937 random(3);
	for (const float light: {0.0f, 0.5f, 1.0f}) {
		CHECK(Picture(1280, 720, light).Read(false).what == FkatSeen::What::Nothing);
	}
	int marks = 0;
	for (int i = 0; i < 300; i++) { // noise that has the beginning
		const auto mark = Any(random);
		Picture    p(1280, 720, 0);
		p.Mark(mark, 0);
		const FkatPlace place {1280, 720};
		for (int n = 0; n < 1 + i % 8; n++) { // some blocks are others
			p.Fill(place.Cells(static_cast<float>(3 + random() % 44), static_cast<float>(random() % 2), 1, 1), static_cast<float>(random() % 2));
		}
		const auto seen = p.Read(false);
		CHECK(seen.what != FkatSeen::What::Nothing);
		marks += seen.what == FkatSeen::What::Read && !(seen.mark == mark) ? 1 : 0;
	}
	CHECK(marks == 0);
	Picture covered(1280, 720, 0);
	covered.Mark(Any(random), 0);
	covered.Fill({500, 0, 200, 20}, 0.8f);
	CHECK(covered.Read(false).what == FkatSeen::What::Broken);
	CHECK(!(FkatPlace {320, 180}.Fits()) && Picture(320, 180, 0).Read(false).what == FkatSeen::What::Nothing && !(FkatPlace {4000, 500}.Fits()));
}

bool Is(const FkatEdge::Part& part, const FkatMark& mark) {
	return part.generated == mark.generated && part.shown == mark.shown % FKAT_EDGE_COUNT;
}
bool IsWhole(const FkatEdge& edge, const FkatMark& mark) {
	return edge.what == FkatEdge::What::Whole && edge.count == 1 && Is(edge.parts[0], mark) && edge.parts[0].from == 0;
}
// The one put up after this one, or some later.
FkatMark After(const FkatMark& mark, uint32_t by) {
	FkatMark next = mark;
	next.shown    = static_cast<uint8_t>(mark.shown + by);
	next.at_us += by * 8000;
	next.generated = by % 2 != 0 ? !mark.generated : mark.generated;
	next.before    = next.generated ? 1 : 0;
	next.phase     = next.generated ? 128 : 0;
	return next;
}

// A picture put together from two is torn where they meet, and whole ones are not.
void TheEdge() {
	std::mt19937 random(4);
	struct Way {
		uint32_t width, height;
		float    white, noise;
		bool     small; // made so from 3840x2160, washed out
	};
	int torn = 0;
	for (const Way way: {Way {3840, 2160, 1, 0, false}, Way {3840, 2160, 0.58f, 0.05f, false}, Way {2560, 1440, 1, 0.1f, true}, Way {1920, 1080, 0.58f, 0.1f, true}, Way {1366, 768, 1, 0.1f, false},
	                     Way {1280, 720, 1, 0.15f, true}, Way {1280, 720, 0.58f, 0.08f, true}, Way {3440, 1440, 1, 0.1f, false}, Way {1280, 960, 1, 0.1f, false}, Way {1280, 536, 1, 0.1f, false}}) {
		for (const float cut: {0.0f, 0.06f, 0.1f, 0.25f, 0.417f, 0.5f, 0.66f, 0.8f, 0.9f}) {
			const auto mark = Any(random), next = After(mark, 1 + random() % 7);
			Picture    p(way.small ? 3840 : way.width, way.small ? 2160 : way.height, 0.6f), q = p;
			p.Mark(mark, mark.at_us, 0, way.white);
			q.Mark(next, next.at_us, 0, way.white);
			if (cut != 0) {
				p.Below(cut, q);
			}
			if (way.small) {
				p = p.Smaller(way.width, way.height);
				p.Haze();
			}
			p.Noise(random, way.noise);
			for (const bool wide: {false, true}) {
				const auto edge = p.ReadEdge(wide);
				if (cut == 0) {
					CHECK(IsWhole(edge, mark) && edge.read >= FKAT_SEGMENTS - 2);
					continue;
				}
				CHECK(edge.what == FkatEdge::What::Torn && edge.count == 2 && Is(edge.parts[0], mark) && Is(edge.parts[1], next) && edge.parts[0].from == 0);
				CHECK(std::abs(edge.parts[1].from - cut) <= 0.75f / FKAT_SEGMENTS); // (a neighbour of the torn segment may be unread as well)
				torn++;
			}
		}
	}
	// Three pictures in one, and the same one again below another.
	const auto mark = Any(random), second = After(mark, 1), third = After(mark, 2);
	Picture    a(1280, 720, 0.5f), b = a, c = a;
	a.Mark(mark, 0);
	b.Mark(second, 0);
	c.Mark(third, 0);
	auto three = a;
	three.Below(0.3f, b);
	three.Below(0.7f, c);
	const auto seen = three.ReadEdge(false);
	CHECK(seen.what == FkatEdge::What::Torn && seen.count == 3 && Is(seen.parts[1], second) && Is(seen.parts[2], third) && std::abs(seen.parts[2].from - 0.7f) < 0.03f);
	three.Below(0.7f, a);
	CHECK(three.ReadEdge(false).count == 3 && Is(three.ReadEdge(false).parts[2], mark));
	// Right below the strip: only it can say so, for a segment alone does not count.
	auto top = a;
	top.Below(0.035f, b);
	CHECK(top.ReadEdge(false).what == FkatEdge::What::Torn && top.ReadEdge(false).parts[1].from < 0.05f && IsWhole(top.ReadEdge(false, false), second));
	std::printf("torn pictures: %d, all found, at the right height\n", torn);
}

// Worn down by more and more noise, a picture is whole or not read. It is never torn, and no part of it another picture.
void WornIsNotTorn(int pictures) {
	std::mt19937 random(5);
	int          whole = 0, unread = 0;
	for (int i = 0; i < pictures; i++) {
		const auto  mark  = Any(random);
		const float white = i % 2 == 0 ? 1.0f : 0.58f, noise = 0.2f + 2.3f * static_cast<float>(i % 100) / 100;
		Picture     p(1280, 720, 0.5f);
		p.Edge(mark, 0, white);
		// (the noise in pieces of 1 to 8 pixels, for that of single ones is gone in the mean; only where the bar is, for the time it takes)
		const uint32_t                        piece = 1u << (i / 100 % 4), columns = FkatPlace {1280, 720}.Edge().width;
		std::uniform_real_distribution<float> by(-noise / 2, noise / 2);
		for (uint32_t y = 0; y < 720; y += piece) {
			for (uint32_t x = 0; x < columns; x += piece) {
				const float add = by(random);
				for (uint32_t k = 0; k < piece * piece; k++) {
					if (y + k / piece < 720 && x + k % piece < columns) {
						p.light[size_t {y + k / piece} * 1280 + x + k % piece] += add * white;
					}
				}
			}
		}
		const auto edge = p.ReadEdge(i % 3 == 0, false);
		CHECK(edge.what != FkatEdge::What::Torn && (edge.what != FkatEdge::What::Whole || IsWhole(edge, mark)));
		whole += edge.what == FkatEdge::What::Whole ? 1 : 0;
		unread += edge.what == FkatEdge::What::Whole ? 0 : 1;
	}
	std::printf("worn pictures: %d whole, %d not read, none torn\n", whole, unread);
	CHECK(whole > pictures / 6 && unread > pictures / 6);
	// Something lies over it, or it is there only in part, as when a picture is being drawn into that had one: whole by the rest when that is nearly all, else not read.
	const auto mark = Any(random);
	Picture    p(1280, 720, 0.5f);
	p.Mark(mark, 0);
	auto covered = p, half = p;
	covered.Fill({0, 212, 300, 40}, 0.8f);
	CHECK(IsWhole(covered.ReadEdge(false), mark) && covered.ReadEdge(false).read < FKAT_SEGMENTS - 1);
	covered.Fill({0, 200, 300, 200}, 0.8f);
	CHECK(covered.ReadEdge(false).what == FkatEdge::What::Unread);
	half.Below(0.3f, Picture(1280, 720, 0.3f));
	CHECK(half.ReadEdge(false).what == FkatEdge::What::Unread);
	// And where there is none nothing is seen.
	for (int i = 0; i < 300; i++) {
		Picture none(1280, 720, 0.5f);
		if (i > 2) {
			for (uint32_t y = 0; y < 720; y += 8) { // blocks as large as those of the bar
				for (uint32_t x = 0; x < 48; x += 6) {
					none.Fill({x, y, 6, 8}, static_cast<float>(random() % 2));
				}
			}
		}
		CHECK(none.ReadEdge(false).what == FkatEdge::What::Nothing);
	}
	CHECK(Picture(320, 180, 0).ReadEdge(false).what == FkatEdge::What::Nothing);
}

// Each colour is far from those of the next three pictures, and the bar with its stripe is narrow.
void TheStripe() {
	for (uint32_t i = 0; i < 16; i++) {
		CHECK(FkatColour(i) == FkatColour(i + 16));
		for (uint32_t k = 1; k <= 3; k++) {
			const auto a = FkatColour(i), b = FkatColour(i + k);
			CHECK(std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]) > 0.6f);
		}
	}
	for (const uint32_t width: {1280u, 1920u, 3840u}) {
		const FkatPlace place {width, width * 9 / 16};
		const auto      stripe = place.EdgeColour();
		CHECK(stripe.x == place.Edge().width && stripe.height == place.height && (stripe.x + stripe.width) * 48 < width + 48 && stripe.x + stripe.width < place.Whole().x);
	}
}

} // namespace

int main(int argc, char** argv) { // fkat_tests [so many worn pictures]
	AsItWasDrawn();
	WhatIsLeftOfIt();
	TheBar();
	NoStrip();
	TheEdge();
	WornIsNotTorn(argc > 1 ? std::atoi(argv[1]) : 6000);
	TheStripe();
	std::printf("fkat_tests: ok\n");
	return 0;
}
