// The player with a graphics card, into memory: what was coded by the made-up host is looked for on the screen, pixel by pixel. And in a window that is not
// shown. Without a graphics card that can code and show it is skipped (77). With VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation Vulkan's own checks run along,
// where they are there.
#include "app/player/player.h"
#include "transport/sleeper.h"

#include "by-fragment.h"
#include "made-up-video.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_internal.h> // for a texture of one's own, as the pages have them

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <random>
#include <string_view>
#include <vector>

extern const unsigned char ROBOTO[]; // the pages' letters (cmake/imgui.cmake)
extern const size_t        ROBOTO_BYTES;

using namespace KytyLink;

namespace {

int g_failed = 0;

void Check(bool ok, const char* what, int line) {
	if (!ok) {
		std::printf("FAILED line %d: %s\n", line, what);
		std::fflush(stdout);
		g_failed++;
	}
}
#define CHECK(x) Check((x), #x, __LINE__)

constexpr size_t MUCH = size_t {32} << 20u; // bytes for a picture: nothing is left out for lack of them

struct Seen {
	std::vector<uint8_t> rgba;
	uint32_t             width  = 0;
	uint32_t             height = 0;

	[[nodiscard]] const uint8_t* At(uint32_t x, uint32_t y) const { return &rgba[(size_t {y} * width + x) * 4]; }
	[[nodiscard]] bool           Is(uint32_t x, uint32_t y, int r, int g, int b, int off = 2) const {
		const auto* p  = At(x, y);
		const bool  ok = std::abs(p[0] - r) <= off && std::abs(p[1] - g) <= off && std::abs(p[2] - b) <= off;
		if (!ok) {
			std::printf("at %u, %u: %d %d %d and not %d %d %d\n", x, y, p[0], p[1], p[2], r, g, b);
		}
		return ok;
	}
};

std::filesystem::path g_folder; // for how the card unpacks; empty: the usual way

struct Stage {
	MadeUpCoder&                  coder;
	MadeUpFeed                    feed;
	ScreenWish                    wish {.memory_rate = 0, .copies = true};
	std::unique_ptr<PlayerScreen> screen = MakeScreen(wish);
	Error                         error;

	explicit Stage(MadeUpCoder& c, uint32_t width, uint32_t height, SDL_Window* window = nullptr): coder(c) {
		Size(width, height);
		screen->Use(nullptr, g_folder);
		if (!screen->Begin(window, feed, error)) {
			std::printf("FAILED the screen does not begin: %s\n", error.Text());
			g_failed++;
		}
	}
	void Size(uint32_t width, uint32_t height) {
		wish.memory_width  = width;
		wish.memory_height = height;
		screen->Set(wish);
	}
	MadeUpPicture Coded(const MadeUpVideo& video, uint32_t frame, size_t bytes = MUCH) {
		MadeUpPicture picture;
		if (!coder.Make(video, frame, bytes, picture)) {
			std::printf("FAILED no picture was coded\n");
			g_failed++;
		}
		return picture;
	}
	Seen Draw(ImDrawData* pages = nullptr, bool title = true) {
		Seen seen;
		if (!screen->Draw(title, pages, error)) {
			std::printf("FAILED not drawn: %s\n", error.Text());
			g_failed++;
		}
		if (!screen->Pixels(seen.rgba, seen.width, seen.height)) {
			std::printf("FAILED no pixels\n");
			g_failed++;
			seen = {std::vector<uint8_t>(size_t {wish.memory_width} * wish.memory_height * 4), wish.memory_width, wish.memory_height};
		}
		return seen;
	}
};

using Colour3 = std::array<float, 3>;

// How near a part of the screen comes to a function of the place in it: dB. `edge`: so many pixels at its border do not count.
double Near(const Seen& seen, uint32_t left, uint32_t top, uint32_t width, uint32_t height, const std::function<Colour3(float, float)>& want, uint32_t edge = 0) {
	double sum = 0;
	double all = 0;
	for (uint32_t y = edge; y + edge < height; y++) {
		for (uint32_t x = edge; x + edge < width; x++) {
			const auto  c = want((static_cast<float>(x) + 0.5f) / static_cast<float>(width), (static_cast<float>(y) + 0.5f) / static_cast<float>(height));
			const auto* p = seen.At(left + x, top + y);
			for (size_t k = 0; k < 3; k++) {
				const double off = p[k] - static_cast<double>(c[k]) * 255;
				sum += off * off;
				all++;
			}
		}
	}
	return 10 * std::log10(255.0 * 255.0 / std::max(sum / all, 1e-6));
}

double Near(const Seen& seen, const std::vector<uint8_t>& rgba) {
	double sum = 0;
	for (size_t i = 0; i < rgba.size() && i < seen.rgba.size(); i++) {
		const double off = i % 4 == 3 ? 0 : static_cast<double>(seen.rgba[i]) - rgba[i];
		sum += off * off;
	}
	return 10 * std::log10(255.0 * 255.0 / std::max(sum / (static_cast<double>(rgba.size()) * 0.75), 1e-6));
}

bool Black(const Seen& seen, uint32_t left, uint32_t top, uint32_t width, uint32_t height) {
	for (uint32_t y = top; y < top + height; y++) {
		for (uint32_t x = left; x < left + width; x++) {
			const auto* p = seen.At(x, y);
			if (p[0] != 0 || p[1] != 0 || p[2] != 0) {
				return false;
			}
		}
	}
	return true;
}

// ---- The title

void Sizes(MadeUpCoder& coder) {
	Stage s(coder, 640, 360);
	CHECK(Black(s.Draw(), 0, 0, 640, 360)); // nothing has come yet
	const MadeUpVideo marked {.width = 640, .height = 360};
	s.feed.Put(s.Coded(marked, 1234));
	auto         seen = s.Draw();
	const double same = Near(seen, MadeUpPixels(marked, 1234));
	std::printf("pixel for pixel: %.1f dB, number %u\n", same, ReadMadeUpNumber(seen.rgba, 640, 360));
	CHECK(same > 38 && ReadMadeUpNumber(seen.rgba, 640, 360) == 1234);
	const auto shown = s.feed.AllShown();
	CHECK(shown.size() == 1 && shown[0].first == 1 && shown[0].second <= NowUs());

	// The same picture, the screen another one.
	s.Size(800, 800);
	seen = s.Draw();
	CHECK(Black(seen, 0, 0, 800, 175) && Black(seen, 0, 625, 800, 175) && !Black(seen, 0, 175, 800, 1) && !Black(seen, 0, 624, 800, 1));
	CHECK(s.feed.AllShown().size() == 1);
	s.Size(1000, 360);
	seen = s.Draw();
	CHECK(Black(seen, 0, 0, 180, 360) && Black(seen, 820, 0, 180, 360) && !Black(seen, 180, 0, 1, 360) && !Black(seen, 819, 0, 1, 360));
	CHECK(ReadMadeUpNumber(MadeUpPixels(marked, 77), 640, 360) == 77);

	struct Case {
		uint32_t from_width, from_height, to_width, to_height;
	};
	for (const auto& c: {Case {1920, 1080, 1280, 720}, Case {640, 360, 1920, 1080}, Case {1280, 720, 1281, 721}, Case {1920, 1080, 320, 180}, Case {1921, 1081, 1366, 769}}) {
		const MadeUpVideo soft {.width = c.from_width, .height = c.from_height, .marks = false};
		s.feed.Put(s.Coded(soft, 40));
		s.Size(c.to_width, c.to_height);
		const double near = Near(s.Draw(), 0, 0, c.to_width, c.to_height, [&](float x, float y) { return MadeUpColour(soft, 40, 0, x, y); });
		std::printf("%ux%u on %ux%u: %.1f dB\n", c.from_width, c.from_height, c.to_width, c.to_height, near);
		CHECK(near > 40);
	}
	// Stripes of one pixel, half the size: an even grey, as bright as the stripes are from afar.
	std::vector<uint8_t> stripes(size_t {1920} * 1080 * 4, 255);
	for (size_t i = 0; i < stripes.size(); i++) {
		stripes[i] = i % 4 == 3 || i / 4 % 1920 % 2 == 0 ? 255 : 0;
	}
	MadeUpPicture striped;
	CHECK(coder.Code(stripes, {.coded_width = 1920, .coded_height = 1080, .flat_width = 1920, .flat_height = 1080}, {}, MUCH, striped));
	s.feed.Put(striped);
	s.Size(960, 540);
	seen = s.Draw();
	CHECK(seen.Is(480, 270, 180, 180, 180, 4) && seen.Is(481, 271, 180, 180, 180, 4) && seen.Is(100, 500, 180, 180, 180, 4));
	s.Size(1111, 625);
	seen     = s.Draw();
	int least = 255;
	int most  = 0;
	for (uint32_t x = 50; x < 1000; x++) {
		least = std::min<int>(least, seen.At(x, 300)[1]);
		most  = std::max<int>(most, seen.At(x, 300)[1]);
	}
	std::printf("stripes of one pixel, 1920 on 1111: from %d to %d\n", least, most);
	CHECK(least > 160 && most < 205);
	std::mt19937 random(4);
	for (int i = 0; i < 40; i++) {
		s.Size(random() % 3000 + 1, random() % 2000 + 1);
		seen = s.Draw();
		CHECK(seen.width == s.wish.memory_width && seen.height == s.wish.memory_height);
	}
	s.Size(1, 1);
	s.Draw();
	CHECK(s.screen->Figures().refused == 0);
}

void NewestCounts(MadeUpCoder& coder) {
	Stage             s(coder, 640, 360);
	const MadeUpVideo video {.width = 640, .height = 360};
	const MadeUpVideo other {.width = 960, .height = 540};
	for (uint32_t frame = 1; frame <= 5; frame++) {
		s.feed.Put(s.Coded(video, frame, 60000));
	}
	CHECK(ReadMadeUpNumber(s.Draw().rgba, 640, 360) == 5 && s.feed.AllShown().size() == 1 && s.feed.AllShown()[0].first == 5);
	for (uint32_t frame = 6; frame <= 20; frame++) { // now and then of another size, as when the network gives less
		s.feed.Put(s.Coded(frame % 5 < 2 ? other : video, frame, 60000));
		CHECK(ReadMadeUpNumber(s.Draw().rgba, 640, 360) == frame);
	}
	const auto before = s.screen->Figures().frames;
	s.Draw();
	s.Draw();
	CHECK(s.screen->Figures().frames == before); // nothing new: nothing is drawn
	s.Draw(nullptr, false);
	CHECK(s.screen->Figures().frames == before + 1);
	const auto black = s.Draw(nullptr, false);
	CHECK(Black(black, 0, 0, 640, 360)); // the title is not to be seen
	s.feed.Put(s.Coded(video, 21));
	s.Draw(nullptr, false);
	CHECK(s.feed.AllShown().size() == 16);
	CHECK(ReadMadeUpNumber(s.Draw().rgba, 640, 360) == 21 && s.feed.AllShown().size() == 17);
}

void Holes(MadeUpCoder& coder) {
	Stage             s(coder, 1280, 720);
	const MadeUpVideo video {.width = 1280, .height = 720};
	const auto        whole  = s.Coded(video, 9, 1280 * 720 / 8);
	const auto        pixels = MadeUpPixels(video, 9);
	s.feed.Put(whole);
	const double all = Near(s.Draw(), pixels);
	std::mt19937 random(5);
	auto         some = whole;
	size_t       gone = 0;
	for (size_t i = some.coarse; i < some.packets.size(); i++) {
		if (random() % 10 < 3) {
			some.packets[i].clear();
			gone++;
		}
	}
	s.feed.Put(some);
	const double less   = Near(s.Draw(), pixels);
	auto         coarse = whole;
	for (size_t i = coarse.coarse; i < coarse.packets.size(); i++) {
		coarse.packets[i].clear();
	}
	s.feed.Put(coarse);
	const double least = Near(s.Draw(), pixels);
	std::printf("%zu packets, %u of them coarse, 1 bit a pixel: whole %.1f dB, %zu missing %.1f dB, the coarse ones alone %.1f dB\n", whole.packets.size(), whole.coarse, all, gone,
	            less, least);
	CHECK(whole.coarse > 0 && whole.coarse < whole.packets.size() && gone > 0 && all > 36 && less > 28 && least > 20);
	CHECK(s.screen->Figures().holes == 2 && s.screen->Figures().refused == 0);

	// What cannot be shown leaves the last one where it is.
	s.feed.Put(whole);
	const auto good = s.Draw();
	const auto why  = [&] { return std::string(s.screen->Figures().refused_why); }; // for the report
	auto       bad  = whole;
	bad.packets[0].assign(1392, 0xff);
	s.feed.Put(bad);
	CHECK(s.Draw().rgba == good.rgba && why() == "its pieces cannot be read" && s.screen->Figures().refused_now == 1);
	bad = whole;
	bad.packets[0].resize(100);
	s.feed.Put(bad);
	CHECK(s.Draw().rgba == good.rgba);
	bad              = whole;
	bad.facts.colour = static_cast<Colour>(99);
	s.feed.Put(bad);
	CHECK(s.Draw().rgba == good.rgba && why() == "this version does not know its coding or its colours" && s.screen->Figures().refused_one == bad.facts);
	bad             = whole;
	bad.facts.codec = static_cast<Codec>(99);
	s.feed.Put(bad);
	CHECK(s.Draw().rgba == good.rgba);
	bad = whole;
	for (auto& packet: bad.packets) {
		packet.clear();
	}
	s.feed.Put(bad);
	CHECK(s.Draw().rgba == good.rgba && s.screen->Figures().refused == 5 && s.screen->Figures().refused_now == 5 && why() == "none of its pieces came");
	CHECK(s.feed.AllShown().size() == 4);
	bad                    = whole;
	bad.facts.coded_width  = bad.facts.flat_width = 16384; // too large: refused before any memory is taken
	bad.facts.coded_height = bad.facts.flat_height = 16384;
	s.feed.Put(bad);
	CHECK(s.Draw().rgba == good.rgba && why() == "it is too large");
	bad                   = whole; // another size than the packets say
	bad.facts.coded_width = 1300;
	s.feed.Put(bad);
	CHECK(Black(s.Draw(), 0, 0, 1280, 720));
	s.feed.Put(whole);
	CHECK(s.Draw().rgba == good.rgba && s.screen->Figures().refused == 7 && s.screen->Figures().refused_now == 0);
}

// Which picture lies where after one that was refused, and after one that says that there is nothing to show.
void WhatIsHeld(MadeUpCoder& coder) {
	Stage             s(coder, 640, 360);
	const MadeUpVideo video {.width = 640, .height = 360};
	const auto        whole = s.Coded(video, 5);
	auto              large = whole; // too large
	large.facts.coded_width = large.facts.flat_width = 16384;
	large.facts.coded_height = large.facts.flat_height = 16384;
	auto broken = whole; // of the same size in memory, only a corner of it is said to be shown, and it cannot be unpacked
	broken.facts.flat_width = broken.facts.flat_height = 100;
	broken.packets[0].assign(1392, 0xff);
	for (const auto* bad: {&large, &broken}) {
		s.Size(640, 360);
		s.feed.Put(whole);
		const auto good = s.Draw();
		s.Size(1000, 360);
		const auto wide = s.Draw();
		s.feed.Put(*bad);
		CHECK(s.Draw().rgba == wide.rgba);
		s.Size(640, 360);
		CHECK(s.Draw().rgba == good.rgba);
	}
	// The same with both eyes, whose tables have to be kept as well.
	const MadeUpVideo eyes {.width = 401, .height = 351, .eyes = true, .columns = 600, .rows = 500, .marks = false};
	s.Size(600, 500);
	s.feed.Put(s.Coded(eyes, 30));
	s.Draw();
	s.feed.Put(large);
	s.Draw();
	CHECK(s.screen->Figures().refused_now == 1);
	s.Size(300, 250);
	const auto held = s.Draw();
	s.feed.Put(s.Coded(eyes, 30));
	CHECK(s.Draw().rgba == held.rgba && !Black(held, 0, 0, 300, 250));

	MadeUpPicture nothing;
	s.feed.Put(large);
	s.Draw();
	s.feed.Put(nothing);
	CHECK(Black(s.Draw(), 0, 0, 300, 250) && s.screen->Figures().refused_now == 0); // black is what there is
	s.Size(640, 360);
	CHECK(Black(s.Draw(), 0, 0, 640, 360));
	s.feed.Put(large);
	CHECK(Black(s.Draw(), 0, 0, 640, 360));
	s.feed.Put(whole);
	CHECK(ReadMadeUpNumber(s.Draw().rgba, 640, 360) == 5 && s.screen->Figures().refused == 5);
}

void LeftEye(MadeUpCoder& coder) {
	Stage             s(coder, 1200, 1000);
	const MadeUpVideo even {.width = 600, .height = 500, .eyes = true, .marks = false};
	s.feed.Put(s.Coded(even, 30));
	double near = Near(s.Draw(), 0, 0, 1200, 1000, [&](float x, float y) { return MadeUpColour(even, 30, 0, x, y); });
	std::printf("an even left eye: %.1f dB\n", near);
	CHECK(near > 40);
	// Squeezed 1200 x 1000 into 800 x 700, and the screen has another shape.
	const MadeUpVideo squeezed {.width = 801, .height = 701, .eyes = true, .columns = 1200, .rows = 1000, .marks = false};
	s.feed.Put(s.Coded(squeezed, 30));
	s.Size(1500, 1000);
	const auto want = [&](float x, float y) { return MadeUpColour(squeezed, 30, 0, x, y); };
	auto       seen = s.Draw();
	near            = Near(seen, 150, 0, 1200, 1000, want);
	const double rim = Near(seen, 1340, 0, 10, 1000, [&](float x, float y) { return want((1190 + x * 10) / 1200, y); });
	std::printf("a squeezed one, spread out: %.1f dB, its right edge %.1f dB\n", near, rim);
	CHECK(near > 38 && rim > 32 && Black(seen, 0, 0, 150, 1000) && Black(seen, 1350, 0, 150, 1000));
	s.Size(480, 400); // small
	near = Near(s.Draw(), 0, 0, 480, 400, want);
	CHECK(near > 38);
	auto broken = s.Coded(squeezed, 31);
	broken.tables.resize(10); // the session has checked them, and still
	s.feed.Put(broken);
	s.Draw();
	std::mt19937 random(6);
	broken = s.Coded(squeezed, 31);
	for (auto& byte: broken.tables) {
		byte = static_cast<uint8_t>(random());
	}
	s.feed.Put(broken);
	s.Draw();
	s.feed.Put(s.Coded(squeezed, 30));
	CHECK(Near(s.Draw(), 0, 0, 480, 400, want) > 38);
}

// ---- What lies over it

std::vector<uint8_t> MenuPixels(uint32_t width, uint32_t height) { // clear, with a half dark box and a red one that is whole
	std::vector<uint8_t> rgba(size_t {width} * height * 4);
	for (uint32_t y = 0; y < height; y++) {
		for (uint32_t x = 0; x < width; x++) {
			uint8_t* p = &rgba[(size_t {y} * width + x) * 4];
			if (x >= width / 4 && x < width / 2 && y >= height / 4 && y < height / 2) {
				p[0] = 10, p[1] = 20, p[2] = 30, p[3] = 128;
			} else if (x >= width / 2 && x < width * 3 / 4 && y >= height / 2 && y < height * 3 / 4) {
				p[0] = 200, p[3] = 255;
			}
		}
	}
	return rgba;
}

void Menu(MadeUpCoder& coder) {
	Stage             s(coder, 640, 360);
	const MadeUpVideo video {.width = 640, .height = 360, .marks = false};
	s.feed.Put(s.Coded(video, 3));
	const auto plain = s.Draw();
	const auto over  = [&](const Seen& seen, uint32_t x, uint32_t y, int r, int g, int b, int a) {
		const auto* p = plain.At(x, y);
		return seen.Is(x, y, r + p[0] * (255 - a) / 255, g + p[1] * (255 - a) / 255, b + p[2] * (255 - a) / 255);
	};
	auto menu = MenuPixels(640, 360);
	s.feed.PutOverlay(menu.data(), 640, 360, true);
	auto seen = s.Draw();
	CHECK(over(seen, 10, 10, 0, 0, 0, 0) && over(seen, 160, 90, 10, 20, 30, 128) && over(seen, 319, 179, 10, 20, 30, 128) && over(seen, 320, 180, 200, 0, 0, 255) &&
	      over(seen, 159, 90, 0, 0, 0, 0) && over(seen, 480, 200, 0, 0, 0, 0));
	for (uint32_t y = 50; y < 60; y++) { // only a part of it
		for (uint32_t x = 20; x < 40; x++) {
			menu[(size_t {y} * 640 + x) * 4 + 1] = menu[(size_t {y} * 640 + x) * 4 + 3] = 255;
		}
	}
	s.feed.PutOverlayPart(menu.data(), {.width = 640, .height = 360, .x = 20, .y = 50, .part_width = 20, .part_height = 10, .wants_input = true});
	seen = s.Draw();
	CHECK(over(seen, 20, 50, 0, 255, 0, 255) && over(seen, 39, 59, 0, 255, 0, 255) && over(seen, 40, 59, 0, 0, 0, 0) && over(seen, 160, 90, 10, 20, 30, 128));
	s.feed.Put(s.Coded(video, 3)); // under it the title goes on
	CHECK(s.Draw().rgba == seen.rgba);
	s.screen->PretendLost();
	s.feed.PutOverlayPart(menu.data(), {.width = 640, .height = 360, .x = 20, .y = 50, .part_width = 20, .part_height = 10, .wants_input = true});
	CHECK(s.Draw().rgba == seen.rgba && s.screen->Figures().lost == 1);

	// Larger than the screen, and of the same shape: it lies where it lay.
	const auto large = MenuPixels(1920, 1080);
	s.feed.PutOverlay(large.data(), 1920, 1080, true);
	seen = s.Draw();
	CHECK(over(seen, 10, 10, 0, 0, 0, 0) && over(seen, 170, 100, 10, 20, 30, 128) && over(seen, 310, 170, 10, 20, 30, 128) && over(seen, 330, 190, 200, 0, 0, 255) &&
	      over(seen, 150, 90, 0, 0, 0, 0));
	s.Size(960, 540);
	seen = s.Draw();
	CHECK(seen.Is(500, 300, 200, 0, 0));
	s.Size(640, 360);
	s.feed.PutOverlay(nullptr, 0, 0, false);
	CHECK(s.Draw().rgba == plain.rgba);
	s.feed.PutOverlay(large.data(), 1920, 1080, true); // and at once again, with the title hidden
	CHECK(Black(s.Draw(nullptr, false), 0, 0, 640, 360));
	CHECK(s.Draw().Is(330, 190, 200, 0, 0));
}

struct Pages {
	ImGuiContext* context = ImGui::CreateContext();

	Pages() {
		ImGui::SetCurrentContext(context);
		ImGui::GetIO().IniFilename = nullptr;
		ImFontConfig config;
		config.FontDataOwnedByAtlas = false;
		ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(ROBOTO), static_cast<int>(ROBOTO_BYTES), 20, &config);
		ReadyForPages(*context);
	}
	~Pages() { ImGui::DestroyContext(context); }
	// A blue box that covers all, a clear one with an edge, and a texture of the pages' own.
	ImDrawData* Frame(uint32_t width, uint32_t height, ImTextureData* picture) {
		ImGui::SetCurrentContext(context);
		ImGui::GetIO().DisplaySize = {static_cast<float>(width), static_cast<float>(height)};
		ImGui::GetIO().DeltaTime   = 0.016f;
		ImGui::NewFrame();
		auto* list = ImGui::GetBackgroundDrawList();
		list->AddRectFilled({100, 50}, {200, 150}, IM_COL32(20, 60, 220, 255));
		list->AddRectFilled({300, 50}, {400, 150}, IM_COL32(0, 0, 0, 128));
		list->AddText({102, 52}, IM_COL32(255, 255, 255, 255), "Hello");
		list->AddImage(picture->GetTexRef(), {300, 200}, {364, 264});
		ImGui::Render();
		return ImGui::GetDrawData();
	}
};

void PagesOver(MadeUpCoder& coder) {
	Pages         pages; // ends after the screen
	ImTextureData picture;
	picture.Create(ImTextureFormat_RGBA32, 64, 64);
	for (int i = 0; i < 64 * 64; i++) {
		const uint8_t colour[4] {30, static_cast<uint8_t>(i % 64 < 32 ? 200 : 0), 90, 255};
		std::copy_n(colour, 4, static_cast<uint8_t*>(picture.GetPixels()) + i * 4);
	}
	picture.SetStatus(ImTextureStatus_WantCreate);
	ImGui::RegisterUserTexture(&picture);
	{
		Stage             s(coder, 640, 360);
		const MadeUpVideo video {.width = 640, .height = 360, .marks = false};
		s.feed.Put(s.Coded(video, 3));
		const auto plain = s.Draw();
		const auto right = [&](const Seen& seen) {
			const auto* p = plain.At(350, 100);
			const auto* q = plain.At(10, 10);
			int white = 0;
			for (uint32_t x = 102; x < 130; x++) {
				white += seen.At(x, 63)[0] > 200 ? 1 : 0;
			}
			return white >= 4 && seen.Is(150, 100, 20, 60, 220) && seen.Is(350, 100, p[0] * 127 / 255, p[1] * 127 / 255, p[2] * 127 / 255) && seen.Is(10, 10, q[0], q[1], q[2], 0) &&
			       seen.Is(310, 210, 30, 200, 90) && seen.Is(350, 210, 30, 0, 90);
		};
		CHECK(right(s.Draw(pages.Frame(640, 360, &picture))));
		CHECK(right(s.Draw(pages.Frame(640, 360, &picture))));
		s.screen->PretendLost();
		CHECK(right(s.Draw(pages.Frame(640, 360, &picture))) && s.screen->Figures().lost == 1);
		const auto alone = s.Draw(pages.Frame(640, 360, &picture), false);
		CHECK(alone.Is(150, 100, 20, 60, 220) && alone.Is(10, 10, 0, 0, 0, 0) && alone.Is(310, 210, 30, 200, 90));
		CHECK(s.Draw().rgba == plain.rgba);
		s.screen->End(); // and once more, with the same pages
		CHECK(s.screen->Begin(nullptr, s.feed, s.error));
		CHECK(s.Draw(pages.Frame(640, 360, &picture), false).Is(310, 210, 30, 200, 90));

		// The pages alone, and the same again: nothing is drawn. Whatever else is another one is a reason to.
		const auto draws = [&](bool title = false, uint32_t width = 640) {
			const uint64_t before = s.screen->Figures().frames;
			s.Draw(pages.Frame(width, 360, &picture), title);
			return s.screen->Figures().frames != before;
		};
		const auto same = [&] { return !draws() && !draws() && s.screen->Figures().same_since != 0; };
		draws(); // (a texture was new in the last one)
		CHECK(same());
		CHECK(draws(true) && draws(true) && s.screen->Figures().same_since == 0 && draws() && same()); // over a title always
		CHECK(draws(false, 639) && s.screen->Figures().same_since == 0 && draws() && same());
		s.Size(700, 360);
		CHECK(draws() && same());
		picture.UpdateRect = {0, 0, 64, 64}; // a picture that is another one now
		picture.SetStatus(ImTextureStatus_WantUpdates);
		CHECK(draws() && draws() && same());
		s.screen->DrawAnew();
		CHECK(draws() && same());
		s.screen->PretendLost();
		CHECK(s.Draw(pages.Frame(640, 360, &picture), false).Is(310, 210, 30, 200, 90));
		s.Draw(nullptr, false);
		CHECK(s.screen->Figures().same_since == 0 && draws());
		s.wish.always = true;
		s.screen->Set(s.wish);
		CHECK(draws() && draws() && s.screen->Figures().same_since == 0);
	}
	ImGui::UnregisterUserTexture(&picture);
}

void LostCard(MadeUpCoder& coder) {
	Stage             s(coder, 640, 360);
	const MadeUpVideo video {.width = 1280, .height = 720};
	s.feed.Put(s.Coded(video, 500));
	const auto before = s.Draw();
	for (int i = 0; i < 3; i++) {
		s.screen->PretendLost();
		s.Size(641 + i, 360);
		s.Draw();
		s.Size(640, 360);
		CHECK(s.Draw().rgba == before.rgba); // nobody has sent it again
	}
	CHECK(s.screen->Figures().lost == 3 && s.feed.AllShown().size() == 1);
	s.screen->PretendLost();
	s.Size(700, 360);
	CHECK(!s.screen->Draw(true, nullptr, s.error) && s.error.Any()); // the fourth within a minute is too much
	s.screen->End();
	CHECK(!s.screen->Draw(true, nullptr, s.error));
	CHECK(s.screen->Begin(nullptr, s.feed, s.error));
	s.feed.Put(s.Coded(video, 501));
	s.Size(640, 360);
	CHECK(ReadMadeUpNumber(s.Draw().rgba, 640, 360) == 501);
}

// ---- HDR

// Reckoned here once more, from the standards and not from the shader.
double PqOf(double nits) {
	const double p = std::pow(std::clamp(nits / 10000, 0.0, 1.0), 2610.0 / 16384);
	return std::pow((3424.0 / 4096 + 2413.0 / 128 * p) / (1 + 2392.0 / 128 * p), 2523.0 / 32);
}
double NitsOf(double pq) {
	const double p = std::pow(std::clamp(pq, 0.0, 1.0), 32.0 / 2523);
	return 10000 * std::pow(std::max(p - 3424.0 / 4096, 0.0) / (2413.0 / 128 - 2392.0 / 128 * p), 16384.0 / 2610);
}
using Three = std::array<double, 3>;
Three SdrOnHdr(double r, double g, double b, double white) { // from 0 to 255 to steps of 1023
	Three c {r, g, b};
	for (double& one: c) {
		one /= 255;
		one = white * (one <= 0.04045 ? one / 12.92 : std::pow((one + 0.055) / 1.055, 2.4));
	}
	return {1023 * PqOf(0.627404 * c[0] + 0.329283 * c[1] + 0.043313 * c[2]), 1023 * PqOf(0.069097 * c[0] + 0.919540 * c[1] + 0.011362 * c[2]),
	        1023 * PqOf(0.016391 * c[0] + 0.088013 * c[1] + 0.895595 * c[2])};
}
Three HdrOnSdr(double r, double g, double b) { // from steps of 1023 to 0 to 255
	const double x = NitsOf(r / 1023) / 203, y = NitsOf(g / 1023) / 203, z = NitsOf(b / 1023) / 203;
	Three        c {1.660491 * x - 0.587641 * y - 0.072850 * z, -0.124550 * x + 1.132900 * y - 0.008349 * z, -0.018151 * x - 0.100579 * y + 1.118730 * z};
	for (double& one: c) {
		one = std::max(one, 0.0);
	}
	const double luma = 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2], most = (10000.0 / 203 - 0.75) / 0.25, over = (luma - 0.75) / 0.25;
	for (double& one: c) {
		one *= luma > 0.75 ? (0.75 + 0.25 * over * (1 + over / (most * most)) / (1 + over)) / luma : 1;
		one = 255 * std::pow(std::min(one, 1.0), 1 / 2.2);
	}
	return c;
}

struct SeenHdr {
	std::vector<uint16_t> rgb;
	uint32_t              width  = 0;
	uint32_t              height = 0;

	[[nodiscard]] bool Is(uint32_t x, uint32_t y, const Three& want, double off = 3) const {
		const auto* p  = &rgb[(size_t {y} * width + x) * 3];
		const bool  ok = std::abs(p[0] - want[0]) <= off && std::abs(p[1] - want[1]) <= off && std::abs(p[2] - want[2]) <= off;
		if (!ok) {
			std::printf("at %u, %u: %d %d %d and not %.1f %.1f %.1f\n", x, y, p[0], p[1], p[2], want[0], want[1], want[2]);
		}
		return ok;
	}
};

SeenHdr DrawHdr(Stage& s, ImDrawData* pages = nullptr) {
	SeenHdr seen;
	if (!s.screen->Draw(true, pages, s.error) || !s.screen->HdrPixels(seen.rgb, seen.width, seen.height)) {
		std::printf("FAILED not drawn in HDR: %s\n", s.error.Text());
		g_failed++;
		seen = {std::vector<uint16_t>(size_t {s.wish.memory_width} * s.wish.memory_height * 3), s.wish.memory_width, s.wish.memory_height};
	}
	return seen;
}

// Fields of one colour each, 80 pixels wide: black, near black, SDR's white, 1000 and 10,000 nits, and strong colours.
constexpr std::array<std::array<uint16_t, 3>, 8> FIELDS = {{{0, 0, 0}, {60, 60, 60}, {594, 594, 594}, {769, 769, 769}, {1023, 1023, 1023}, {700, 200, 150}, {250, 640, 300}, {150, 250, 720}}};

MadeUpPicture Fields(MadeUpCoder& coder) {
	std::vector<uint16_t> rgb;
	for (uint32_t i = 0; i < 640 * 360; i++) {
		const auto& c = FIELDS[i % 640 / 80];
		rgb.insert(rgb.end(), c.begin(), c.end());
	}
	MadeUpPicture picture;
	if (!coder.CodeTen(rgb, {.colour = Colour::Hdr10, .coded_width = 640, .coded_height = 360, .flat_width = 640, .flat_height = 360}, MUCH, picture)) {
		std::printf("FAILED no HDR picture was coded\n");
		g_failed++;
	}
	return picture;
}

void Hdr(MadeUpCoder& coder) {
	Stage s(coder, 640, 360);
	s.wish.memory_hdr = true;
	s.screen->Set(s.wish);
	CHECK(s.screen->Can().hdr && s.screen->Can().width == 640);
	const auto fields = Fields(coder);
	s.feed.Put(fields);
	const auto seen = DrawHdr(s);
	const auto own  = [&](const SeenHdr& what, uint32_t i, uint32_t y = 180) { return what.Is(i * 80 + 40, y, {double(FIELDS[i][0]), double(FIELDS[i][1]), double(FIELDS[i][2])}); };
	for (uint32_t i = 0; i < FIELDS.size(); i++) {
		CHECK(own(seen, i)); // as it was sent
	}
	CHECK(s.screen->Figures().hdr && s.screen->Figures().refused == 0 && s.screen->Figures().sdr_nits == 203);
	const MadeUpVideo soft {.width = 640, .height = 360, .marks = false, .hdr = true};
	const auto        off = [&](const SeenHdr& what) { // from what was drawn, in steps, over the whole picture
		double sum = 0;
		for (uint32_t y = 0; y < what.height; y++) {
			for (uint32_t x = 0; x < what.width; x++) {
				const auto c = MadeUpColour(soft, 40, 0, (static_cast<float>(x) + 0.5f) / static_cast<float>(what.width), (static_cast<float>(y) + 0.5f) / static_cast<float>(what.height));
				for (size_t k = 0; k < 3; k++) {
					sum += std::abs(what.rgb[(size_t {y} * what.width + x) * 3 + k] - static_cast<double>(c[k]) * 1023);
				}
			}
		}
		return sum / (what.width * what.height * 3.0);
	};
	s.feed.Put(s.Coded(soft, 40));
	const double same = off(DrawHdr(s));
	s.Size(960, 540);
	const double larger = off(DrawHdr(s));
	s.Size(400, 225);
	const double smaller = off(DrawHdr(s));
	s.Size(640, 360);
	std::printf("HDR: %.2f of 1023 steps off, larger %.2f, smaller %.2f\n", same, larger, smaller);
	CHECK(same < 1.5 && larger < 2 && smaller < 3);

	// The same on a screen that does not show it (any more), at once, by the rule that the emulator has for such a screen.
	s.feed.Put(fields);
	DrawHdr(s);
	s.wish.memory_hdr = false;
	s.screen->Set(s.wish);
	const auto sdr = s.Draw();
	SeenHdr    none;
	CHECK(!s.screen->HdrPixels(none.rgb, none.width, none.height) && !s.screen->Can().hdr && !s.screen->Figures().hdr && s.screen->Figures().sdr_nits == 0);
	for (uint32_t i = 0; i < FIELDS.size(); i++) {
		const auto want = HdrOnSdr(FIELDS[i][0], FIELDS[i][1], FIELDS[i][2]);
		CHECK(sdr.Is(i * 80 + 40, 180, static_cast<int>(want[0] + 0.5), static_cast<int>(want[1] + 0.5), static_cast<int>(want[2] + 0.5), 3));
	}
	s.wish.memory_hdr = true;
	s.screen->Set(s.wish);
	CHECK(DrawHdr(s).rgb == seen.rgb);

	// The menu over it.
	const auto menu = MenuPixels(640, 360);
	s.feed.PutOverlay(menu.data(), 640, 360, true);
	const auto half = [&](uint32_t i, const Three& over, double alpha) { // mixed as the screen's numbers
		return Three {over[0] * alpha + FIELDS[i][0] * (1 - alpha), over[1] * alpha + FIELDS[i][1] * (1 - alpha), over[2] * alpha + FIELDS[i][2] * (1 - alpha)};
	};
	const double part = 128.0 / 255;
	const Three  dark = SdrOnHdr(10 / part, 20 / part, 30 / part, 203);
	auto         with = DrawHdr(s);
	CHECK(own(with, 0, 10) && own(with, 6) && with.Is(200, 120, half(2, dark, part)) && with.Is(280, 120, half(3, dark, part)) && with.Is(400, 220, SdrOnHdr(200, 0, 0, 203)));
	s.wish.memory_white = 120; // the system's is another
	s.screen->Set(s.wish);
	with = DrawHdr(s);
	CHECK(own(with, 6) && with.Is(400, 220, SdrOnHdr(200, 0, 0, 120)) && with.Is(280, 120, half(3, SdrOnHdr(10 / part, 20 / part, 30 / part, 120), part)));
	std::vector<uint8_t> white(size_t {1280} * 720 * 4, 255); // larger than the screen: scaled first
	s.feed.PutOverlay(white.data(), 1280, 720, true);
	CHECK(DrawHdr(s).Is(300, 200, {1023 * PqOf(120), 1023 * PqOf(120), 1023 * PqOf(120)}));
	s.feed.PutOverlay(nullptr, 0, 0, false);
	CHECK(DrawHdr(s).rgb == seen.rgb);

	// A card that is lost, in the middle of it.
	s.screen->PretendLost();
	s.Size(641, 360);
	DrawHdr(s);
	s.Size(640, 360);
	CHECK(DrawHdr(s).rgb == seen.rgb && s.screen->Figures().lost == 1);
}

// ---- Full colour

// Every pixel has another colour than its neighbours, and all have about the same brightness: with colour at half the size it is one grey.
constexpr std::array<std::array<uint8_t, 3>, 4> DOTS = {{{230, 60, 60}, {40, 130, 40}, {60, 90, 230}, {200, 60, 190}}};
size_t DotAt(size_t x, size_t y) {
	return (x + y * 2) % DOTS.size();
}

// Nobody has looked yet whether this card unpacks it right: then it is not asked for, whatever is shown meanwhile. After that it is.
void NotBeforeItIsKnown(MadeUpCoder& coder) {
	g_folder = FolderThatSays("screen-tests-new", "compute right 300\nfragment right 900\n");
	{
		Stage s(coder, 640, 360);
		s.feed.Put(s.Coded({.width = 640, .height = 360}, 1));
		s.Draw();
		CHECK(!s.screen->Can().full_colour);
		int draws = 0;
		do {
			s.Draw(nullptr, false);
		} while (s.screen->Figures().looks && ++draws < 1000);
		CHECK(s.screen->Can().full_colour && draws > 10);
	}
	{
		Stage s(coder, 640, 360); // the next start
		CHECK(s.screen->Can().full_colour);
	}
	std::filesystem::remove_all(g_folder);
	g_folder.clear();
	Stage s(coder, 640, 360); // it cannot be kept, and so it is not looked at
	CHECK(!s.screen->Can().full_colour);
}

void FullColour(MadeUpCoder& coder) {
	Stage s(coder, 640, 360);
	CHECK(s.screen->Can().full_colour);
	PictureFacts          facts {.codec = Codec::PyroWave1Full, .coded_width = 640, .coded_height = 360, .flat_width = 640, .flat_height = 360};
	std::vector<uint8_t>  dots;
	std::vector<uint16_t> wide;
	for (size_t i = 0; i < size_t {640} * 360; i++) {
		for (const uint8_t one: DOTS[DotAt(i % 640, i / 640)]) {
			dots.push_back(one);
			wide.push_back(static_cast<uint16_t>(one * 4));
		}
		dots.push_back(255);
	}
	const auto coded = [&](Codec codec) {
		MadeUpPicture picture;
		facts.codec = codec;
		CHECK(coder.Code(dots, facts, {}, MUCH, picture));
		return picture;
	};
	const auto full = coded(Codec::PyroWave1Full), half = coded(Codec::PyroWave1);
	s.feed.Put(half);
	const double grey = Near(s.Draw(), dots);
	s.feed.Put(full);
	const auto   seen = s.Draw();
	const double near = Near(seen, dots);
	std::printf("dots of one pixel: %.1f dB in 4:2:0, %.1f in 4:4:4\n", grey, near);
	CHECK(grey < 16 && near > 34 && s.screen->Figures().refused == 0);
	s.feed.Put(half); // each picture for itself
	CHECK(Near(s.Draw(), dots) == grey);
	s.feed.Put(full);
	CHECK(s.Draw().rgba == seen.rgba);
	// Three times as large: the middle of each pixel still has its colour, and nothing is moved.
	s.Size(1920, 1080);
	const auto large = s.Draw();
	double     off   = 0;
	for (uint32_t y = 100; y < 200; y++) {
		for (uint32_t x = 100; x < 200; x++) {
			for (size_t k = 0; k < 3; k++) {
				off = std::max(off, std::abs(double {large.At(x * 3 + 1, y * 3 + 1)[k] * 1.0} - seen.At(x, y)[k]));
			}
		}
	}
	std::printf("three times as large: %.0f steps off at most\n", off);
	CHECK(off < 40);
	for (const auto& [to_width, to_height]: {std::pair {960u, 540u}, {1281u, 721u}, {1920u, 1080u}}) { // an odd size, smaller and larger
		const MadeUpVideo soft {.width = 1281, .height = 721, .marks = false, .full = true};
		s.feed.Put(s.Coded(soft, 40));
		s.Size(to_width, to_height);
		const double soft_near = Near(s.Draw(), 0, 0, to_width, to_height, [&](float x, float y) { return MadeUpColour(soft, 40, 0, x, y); }, 4); // (at the edge a line stays black: it has not quite the same shape)
		std::printf("1281x721 in 4:4:4 on %ux%u: %.1f dB\n", to_width, to_height, soft_near);
		CHECK(soft_near > 40);
	}

	// In HDR, 10 bits.
	s.Size(640, 360);
	s.wish.memory_hdr = true;
	s.screen->Set(s.wish);
	MadeUpPicture hdr;
	facts.codec  = Codec::PyroWave1Full;
	facts.colour = Colour::Hdr10;
	CHECK(coder.CodeTen(wide, facts, MUCH, hdr));
	s.feed.Put(hdr);
	const auto dark = DrawHdr(s);
	double     sum  = 0;
	for (size_t i = 0; i < wide.size(); i++) {
		sum += std::abs(double {dark.rgb[i] * 1.0} - wide[i]);
	}
	std::printf("HDR in 4:4:4: %.2f of 1023 steps off\n", sum / static_cast<double>(wide.size()));
	CHECK(sum / static_cast<double>(wide.size()) < 14 && s.screen->Figures().hdr && s.screen->Figures().refused == 0);
	s.wish.memory_hdr = false;
	s.screen->Set(s.wish);

	// More pixels than there may be: refused before any memory is taken, and the last one stays.
	s.feed.Put(full);
	CHECK(s.Draw().rgba == seen.rgba);
	auto more              = full;
	more.facts.coded_width = more.facts.flat_width = 8192;
	more.facts.coded_height = more.facts.flat_height = 2306;
	s.feed.Put(more);
	CHECK(s.Draw().rgba == seen.rgba && s.screen->Figures().refused == 1 && s.screen->Can().full_colour);
	// No room for it: the screen says so, and takes 4:2:0 of the same size. A smaller one may be tried again.
	s.feed.Put(half);
	s.Draw();
	s.screen->PretendNoRoom();
	s.feed.Put(full);
	s.Draw();
	CHECK(s.screen->Figures().refused == 2 && !s.screen->Can().full_colour && std::string(s.screen->Figures().refused_why) == "the graphics card has no room for it");
	s.feed.Put(half);
	CHECK(Near(s.Draw(), dots) == grey && !s.screen->Can().full_colour);
	s.screen->TryFullColourAgain(); // another connection
	CHECK(s.screen->Can().full_colour);
	s.feed.Put(full);
	CHECK(s.Draw().rgba == seen.rgba);
	s.feed.Put(half);
	s.Draw();
	s.screen->PretendNoRoom();
	s.feed.Put(full);
	s.Draw();
	CHECK(s.screen->Figures().refused == 3 && !s.screen->Can().full_colour);
	s.feed.Put(s.Coded({.width = 320, .height = 180}, 7));
	s.Draw();
	CHECK(s.screen->Can().full_colour);
	s.screen->PretendNoRoom(); // for one in 4:2:0 it says nothing about full colour
	s.feed.Put(half);
	s.Draw();
	CHECK(s.screen->Figures().refused == 4 && s.screen->Can().full_colour);
	// Noise in all three planes takes more than PyroWave has room for at first: what comes is coarse, and the next one is right.
	std::mt19937         random(8);
	std::vector<uint8_t> noise(dots.size(), 255);
	for (uint8_t& one: noise) {
		one = static_cast<uint8_t>(random());
	}
	MadeUpPicture loud;
	facts.colour = Colour::Sdr709;
	CHECK(coder.Code(noise, facts, {}, 640 * 360 / 8 * 3 / 2, loud));
	s.feed.Put(loud);
	std::printf("noise: %.1f dB\n", Near(s.Draw(), noise));
	s.feed.Put(full);
	CHECK(s.Draw().rgba == seen.rgba);
}

// The title goes from one to the other: each picture is right at once, also with the menu there and with a size of its own.
void HdrTurns(MadeUpCoder& coder) {
	Stage s(coder, 640, 360);
	s.wish.memory_hdr = true;
	s.screen->Set(s.wish);
	const auto        menu   = MenuPixels(640, 360);
	const auto        fields = Fields(coder);
	const MadeUpVideo video {.width = 1280, .height = 720};
	s.feed.PutOverlay(menu.data(), 640, 360, false);
	s.feed.Put(s.Coded(video, 77));
	const auto sdr = s.Draw();
	CHECK(!s.screen->Figures().hdr && sdr.Is(400, 220, 200, 0, 0));
	s.feed.Put(fields);
	const auto hdr = DrawHdr(s);
	CHECK(s.screen->Figures().hdr && hdr.Is(400, 220, SdrOnHdr(200, 0, 0, 203)) && hdr.Is(520, 60, {250, 640, 300}));
	for (int i = 0; i < 12; i++) {
		s.feed.Put(s.Coded(video, 77));
		CHECK(s.Draw().rgba == sdr.rgba);
		s.feed.Put(fields);
		CHECK(DrawHdr(s).rgb == hdr.rgb);
	}
	// One that is refused changes nothing; black has no colour of its own; without the title the screen is SDR.
	auto bad = fields;
	bad.packets[0].assign(1392, 0xff);
	s.feed.Put(bad);
	CHECK(DrawHdr(s).rgb == hdr.rgb && s.screen->Figures().refused == 1);
	SeenHdr none;
	CHECK(Black(s.Draw(nullptr, false), 0, 0, 640, 360) && !s.screen->HdrPixels(none.rgb, none.width, none.height) && !s.screen->Figures().hdr);
	CHECK(DrawHdr(s).rgb == hdr.rgb);
	s.feed.Put(MadeUpPicture {});
	CHECK(DrawHdr(s).Is(10, 10, {0, 0, 0}, 0) && !s.screen->Figures().hdr);
}

// The pages over HDR: a blue box, a half dark one, letters and a picture of their own, and the same pages without it.
void HdrPages(MadeUpCoder& coder) {
	Pages         pages;
	ImTextureData picture;
	picture.Create(ImTextureFormat_RGBA32, 64, 64);
	for (int i = 0; i < 64 * 64; i++) {
		const uint8_t colour[4] {30, 200, 90, 255};
		std::copy_n(colour, 4, static_cast<uint8_t*>(picture.GetPixels()) + i * 4);
	}
	picture.SetStatus(ImTextureStatus_WantCreate);
	ImGui::RegisterUserTexture(&picture);
	{
		Stage s(coder, 640, 360);
		s.wish.memory_hdr = true;
		s.screen->Set(s.wish);
		CHECK(s.Draw(pages.Frame(640, 360, &picture), false).Is(150, 100, 20, 60, 220)); // alone they are SDR
		s.feed.Put(Fields(coder));
		for (int i = 0; i < 2; i++) {
			const auto seen = DrawHdr(s, pages.Frame(640, 360, &picture));
			CHECK(seen.Is(150, 100, SdrOnHdr(20, 60, 220, 203)) && seen.Is(330, 210, SdrOnHdr(30, 200, 90, 203)) && seen.Is(350, 20, {1023, 1023, 1023}));
			CHECK(seen.Is(360, 100, {1023 * 127.0 / 255, 1023 * 127.0 / 255, 1023 * 127.0 / 255}));
			s.screen->PretendLost();
		}
		s.Draw(pages.Frame(640, 360, &picture), false);
		CHECK(DrawHdr(s).Is(150, 100, {60, 60, 60}));
	}
	ImGui::UnregisterUserTexture(&picture);
}

// In a window that nobody sees.
void Window(MadeUpCoder& coder) {
	if (!SDL_Init(SDL_INIT_VIDEO)) {
		std::printf("no window: %s\n", SDL_GetError());
		return;
	}
	SDL_Window* window = SDL_CreateWindow("KytyLink test", 800, 450, SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE);
	if (window == nullptr) {
		std::printf("no window for Vulkan: %s\n", SDL_GetError());
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
		return;
	}
	{
		{
			MadeUpFeed feed;
			Error      error;
			const auto tried = MakeScreen({});
			if (!tried->Begin(window, feed, error)) {
				std::printf("no window by '%s' on this graphics card: %s\n", SDL_GetCurrentVideoDriver(), error.Text());
				tried->End();
				SDL_DestroyWindow(window);
				SDL_QuitSubSystem(SDL_INIT_VIDEO);
				return;
			}
		}
		Stage      s(coder, 0, 0, window);
		std::printf("HDR: %s\n", (s.screen->Can(), s.screen->Draw(true, nullptr, s.error), s.screen->Figures().hdr_why)); // as this machine has it
		s.screen->PretendHdr(false);
		const auto can = s.screen->Can();
		std::printf("window by '%s', the screen: %ux%u, %.3f Hz\n", SDL_GetCurrentVideoDriver(), can.width, can.height, can.rate / 1000.0);
		CHECK(can.width >= 640 && can.height >= 400 && can.rate >= 20000 && !can.hdr);
		const MadeUpVideo video {.width = 1280, .height = 720};
		uint32_t          frame = 0;
		int               read  = 0;
		const auto        play  = [&](int count) {
			for (int i = 0; i < count; i++) {
				s.feed.Put(s.Coded(video, ++frame, 100000));
				CHECK(s.screen->Draw(true, nullptr, s.error));
				Seen seen;
				if (s.screen->Pixels(seen.rgba, seen.width, seen.height)) {
					const uint32_t high = seen.width * 9 / 16; // every size here has bars above and below, or none
					const uint32_t top  = (seen.height - high) / 2;
					read += ReadMadeUpNumber(std::span(seen.rgba).subspan(size_t {top} * seen.width * 4), seen.width, high) == frame ? 1 : 0;
				}
				SDL_PumpEvents();
			}
		};
		play(20);
		const auto counts = [&] { return s.feed.AllShown().size(); };
		std::printf("20 pictures into the window: %zu shown, %d read back\n", counts(), read);
		CHECK(counts() == 20 && read == 20);
		for (int i = 0; i < 12; i++) {
			SDL_SetWindowSize(window, 640 + i * 32, 400 + i * 18);
			SDL_SyncWindow(window);
			play(2);
		}
		std::printf("12 sizes: %zu shown, %d read back\n", counts(), read);
		CHECK(counts() == 44 && read == 44);
		s.wish.showing = Showing::AtOnce;
		s.screen->Set(s.wish);
		play(3);
		std::printf("tearing: %zu shown, %d read back\n", counts(), read);
		s.screen->PretendLost();
		play(3);
		CHECK(counts() == 50 && read == 50 && s.screen->Figures().lost == 1);
		s.wish.showing = Showing::InOrder;
		s.screen->Set(s.wish);
		play(30);
		std::printf("in order: %zu shown, %d read back\n", counts(), read);
		CHECK(counts() == 80 && read == 80);
		s.wish.showing = Showing::Newest;
		s.screen->Set(s.wish);
		// The pace: nothing new comes, and a frame is waited for all the same.
		const uint64_t began = NowUs();
		for (int i = 0; i < 30; i++) {
			CHECK(s.screen->Draw(true, nullptr, s.error));
		}
		const double took = static_cast<double>(NowUs() - began) / 1000;
		std::printf("30 refreshes without anything new: %.1f ms, by the screen %.1f\n", took, 30e6 / can.rate);
		CHECK(took > 28e6 / can.rate && took < 45e6 / can.rate + 30 * 16); // (Windows wakes MadeUpFeed::Wait only every 16 ms while the window is hidden)
		// The window's own images change with the title's colour, and with what the system says of the screen. Whether they can is the driver's.
		s.screen->PretendHdr(true);
		if (!s.screen->Can().hdr) {
			std::printf("HDR in the window: %s\n", (s.screen->Draw(true, nullptr, s.error), s.screen->Figures().hdr_why));
		} else {
			const MadeUpVideo pq {.width = 1280, .height = 720, .hdr = true};
			SeenHdr           seen;
			int               right = 0;
			for (int i = 0; i < 12; i++) {
				const auto next = [&](const MadeUpVideo& what) {
					s.feed.Put(s.Coded(what, ++frame, 150000));
					CHECK(s.screen->Draw(true, nullptr, s.error));
					Seen all;
					CHECK(s.screen->Pixels(all.rgba, all.width, all.height));
					const uint32_t high = all.width * 9 / 16, top = (all.height - high) / 2;
					SDL_PumpEvents();
					const auto number = ReadMadeUpNumber(std::span(all.rgba).subspan(size_t {top} * all.width * 4), all.width, high);
					if (number != frame) {
						std::printf("picture %u and not %u, %ux%u, in HDR %d\n", number, frame, all.width, all.height, s.screen->Figures().hdr);
					}
					return number == frame;
				};
				right += next(pq) && s.screen->HdrPixels(seen.rgb, seen.width, seen.height) && s.screen->Figures().hdr ? 1 : 0;
				s.screen->PretendHdr(false); // the window goes to another screen while pictures are on their way
				CHECK(!s.screen->Can().hdr);
				right += next(pq) && !s.screen->HdrPixels(seen.rgb, seen.width, seen.height) && !s.screen->Figures().hdr ? 1 : 0;
				s.screen->PretendHdr(true);
				right += next(video) && !s.screen->HdrPixels(seen.rgb, seen.width, seen.height) ? 1 : 0;
			}
			// What the title keeps to is told to the screen: with the next pictures in HDR, once, and not with those in SDR.
			const auto first = LightOfNits(1000, 600, 0.01f), second = LightOfNits(700, 300, 0.05f);
			const auto told  = [&](const std::optional<ScreenLight>& light, const MadeUpVideo& what) {
				s.wish.title_light = light;
				s.screen->Set(s.wish);
				s.feed.Put(s.Coded(what, ++frame, 150000));
				CHECK(s.screen->Draw(true, nullptr, s.error) && s.screen->Draw(true, nullptr, s.error));
				return s.screen->Figures().told;
			};
			const bool tells = told(first, pq) == first;
			std::printf("HDR metadata: %s\n", tells ? "told" : "this driver takes none");
			CHECK(tells == s.screen->Figures().tells);
			CHECK(!tells || (told(second, pq) == second && !told(second, video) && told(second, pq) == second && !told({}, pq) && s.screen->Figures().hdr));
			std::printf("HDR in the window: %d of 36 pictures right, SDR's white %.0f nits\n", right, static_cast<double>(s.screen->Figures().sdr_nits));
			CHECK(right == 36);
		}
	}
	SDL_DestroyWindow(window);
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

// Kilobytes that this program has now; 0: not known here.
size_t Memory() {
	size_t pages = 0;
#ifdef __linux__
	if (FILE* f = std::fopen("/proc/self/statm", "r")) {
		size_t all = 0;
		if (std::fscanf(f, "%zu %zu", &all, &pages) != 2) {
			pages = 0;
		}
		std::fclose(f);
	}
#endif
	return pages * 4;
}

void KeepsNoMore(MadeUpCoder& coder) {
	Stage         s(coder, 640, 360);
	const auto    menu  = MenuPixels(1280, 720);
	const auto    large = s.Coded({.width = 1920, .height = 1080}, 1, 250000);
	const auto    small = s.Coded({.width = 1280, .height = 720}, 1, 100000);
	size_t        before = 0;
	for (int i = 0; i < 240; i++) {
		if (i == 40) {
			before = Memory();
		}
		s.feed.Put(i % 2 == 0 ? large : small);
		s.feed.PutOverlay(i % 2 == 0 ? menu.data() : nullptr, i % 2 == 0 ? 1280 : 0, i % 2 == 0 ? 720 : 0, false);
		s.Size(640 + static_cast<uint32_t>(i % 7) * 100, 480);
		CHECK(s.screen->Draw(true, nullptr, s.error));
	}
	const size_t after = Memory();
	std::printf("200 times another size of all: from %zu to %zu KB\n", before, after);
	CHECK(after < before + 20000 || before == 0);
}

void Pace(MadeUpCoder& coder) {
	Stage s(coder, 640, 360);
	s.wish.memory_rate = 50000;
	s.screen->Set(s.wish);
	const auto picture = s.Coded({.width = 640, .height = 360}, 1, 60000);
	s.Draw();
	uint64_t began = NowUs();
	for (int i = 0; i < 50; i++) {
		s.screen->Draw(false, nullptr, s.error);
	}
	double took = static_cast<double>(NowUs() - began) / 1000;
	std::printf("50 refreshes of 20 ms: %.1f ms\n", took);
	CHECK(took > 960 && took < 1100);
	// What comes in between is drawn at once.
	s.feed.Put(picture);
	s.Draw();
	s.Draw();
	std::thread later([&] {
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
		s.feed.Put(picture);
	});
	began = NowUs();
	s.screen->Draw(true, nullptr, s.error);
	took = static_cast<double>(NowUs() - began) / 1000;
	later.join();
	std::printf("a picture 5 ms after the last refresh: handed on after %.1f ms\n", took);
	CHECK(s.feed.AllShown().size() == 2 && took < 18);
}

// Bytes that were changed on the way, although they are sealed: nothing may break. Only when asked for, because a graphics card's driver may not take it well.
void Damaged(MadeUpCoder& coder) {
	Stage             s(coder, 640, 360);
	const MadeUpVideo video {.width = 640, .height = 360};
	const auto        whole = s.Coded(video, 8, 60000);
	std::mt19937      random(7);
	for (int i = 0; i < 400; i++) {
		auto bad = whole;
		for (uint32_t k = random() % 20 + 1; k != 0; k--) {
			auto& packet = bad.packets[random() % bad.packets.size()];
			if (!packet.empty()) {
				packet[random() % packet.size()] = static_cast<uint8_t>(random());
			}
		}
		if (random() % 4 == 0) {
			auto& packet = bad.packets[random() % bad.packets.size()];
			packet.resize(random() % (packet.size() + 1));
		}
		s.feed.Put(bad);
		s.Draw();
	}
	s.feed.Put(whole);
	CHECK(ReadMadeUpNumber(s.Draw().rgba, 640, 360) == 8);
	std::printf("400 damaged pictures: %llu refused\n", static_cast<unsigned long long>(s.screen->Figures().refused));
}

} // namespace

int main(int argc, char** argv) {
	std::setvbuf(stdout, nullptr, _IONBF, 0); // what was said last is seen when something breaks
	MadeUpCoder coder;
	{
		MadeUpFeed feed;
		Error      error;
		const auto screen = MakeScreen({});
		if (!coder.Begin() || !screen->Begin(nullptr, feed, error)) {
			std::printf("skipped: %s\n", error.Any() ? error.Text() : "no graphics card can code");
			return 77;
		}
		std::printf("%s\n", screen->Figures().card);
	}
	Sizes(coder);
	NewestCounts(coder);
	Holes(coder);
	WhatIsHeld(coder);
	LeftEye(coder);
	Menu(coder);
	PagesOver(coder);
	LostCard(coder);
	Hdr(coder);
	NotBeforeItIsKnown(coder);
	g_folder = FolderThatSays("screen-tests-compute", "compute right 1\nfragment wrong 0\nfull-colour right 1\n");
	FullColour(coder);
	std::filesystem::remove_all(g_folder);
	g_folder.clear();
	HdrTurns(coder);
	HdrPages(coder);
	KeepsNoMore(coder);
	Pace(coder);
	// PyroWave's other way of unpacking.
	g_folder = FolderForFragment("screen-tests-fragment");
	CHECK(!g_folder.empty());
	Sizes(coder);
	Holes(coder);
	WhatIsHeld(coder);
	LeftEye(coder);
	LostCard(coder);
	Hdr(coder);
	FullColour(coder);
	std::filesystem::remove_all(g_folder);
	g_folder.clear();
	for (int i = 1; i < argc; i++) {
		if (std::string_view(argv[i]) == "damaged") {
			Damaged(coder);
		}
	}
	Window(coder);
	SDL_Quit();
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed);
	return g_failed == 0 ? 0 : 1;
}
