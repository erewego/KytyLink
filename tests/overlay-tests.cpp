// The emulator's menu on its way: packing without loss, messages, and what the app has of it after all kinds of changes.
#include "protocol/overlay.h"
#include "protocol/overlayCode.h"

#include "made-up-network.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <span>
#include <vector>

using namespace KytyLink;

namespace {

int  g_failed    = 0;
bool g_no_memory = false; // for what asks with std::nothrow, as the library does

void Check(bool ok, const char* what, int line) {
	if (!ok) {
		std::printf("FAILED line %d: %s\n", line, what);
		g_failed++;
	}
}
#define CHECK(x) Check((x), #x, __LINE__)

} // namespace

void* operator new[](size_t size, const std::nothrow_t& /*none*/) noexcept {
	return g_no_memory ? nullptr : std::malloc(size);
}
void* operator new[](size_t size) {
	void* p = std::malloc(size);
	if (p == nullptr) {
		std::abort();
	}
	return p;
}
void operator delete[](void* p) noexcept {
	std::free(p);
}
void operator delete[](void* p, size_t /*size*/) noexcept {
	std::free(p);
}
void operator delete[](void* p, const std::nothrow_t& /*none*/) noexcept {
	std::free(p);
}

namespace {

using Bytes = std::vector<uint8_t>;

struct Picture {
	uint32_t width = 0, height = 0;
	Bytes    rgba;

	Picture() = default;
	Picture(uint32_t w, uint32_t h): width(w), height(h), rgba(size_t {w} * h * 4) {}
	[[nodiscard]] uint8_t* At(uint32_t x, uint32_t y) { return rgba.data() + (size_t {y} * width + x) * 4; }
	bool                   operator==(const Picture&) const = default;
};

// Panels, soft edges, text and noise, as menus have them, in one rectangle.
void Draw(Picture& p, uint32_t x0, uint32_t y0, uint32_t w, uint32_t h, Dice& dice) {
	const uint32_t kind = dice.Below(5);
	const uint32_t flat = static_cast<uint32_t>(dice.Next());
	for (uint32_t y = y0; y < y0 + h; y++) {
		for (uint32_t x = x0; x < x0 + w; x++) {
			uint32_t pixel = flat;
			switch (kind) {
				case 1: pixel = 0; break;
				case 2: pixel = (x - x0) * 0x01010101u; break;
				case 3: pixel = dice.Below(4) == 0 ? 0xffffffffu : flat; break;
				case 4: pixel = static_cast<uint32_t>(dice.Next()); break;
				default: break;
			}
			std::memcpy(p.At(x, y), &pixel, 4);
		}
	}
}

Bytes Encoded(Picture& p, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
	Bytes coded(OverlayCodeRoom(w, h));
	coded.resize(EncodeOverlay(p.At(x, y), size_t {p.width} * 4, w, h, coded));
	return coded;
}

void Code() {
	Dice dice(3);
	for (int i = 0; i < 3000; i++) {
		Picture        p(1 + dice.Below(90), 1 + dice.Below(60));
		for (int n = 0; n < 4; n++) {
			const uint32_t x = dice.Below(p.width), y = dice.Below(p.height);
			Draw(p, x, y, 1 + dice.Below(p.width - x), 1 + dice.Below(p.height - y), dice);
		}
		const uint32_t x = dice.Below(p.width), y = dice.Below(p.height), w = 1 + dice.Below(p.width - x), h = 1 + dice.Below(p.height - y);
		Bytes          coded = Encoded(p, x, y, w, h);
		CHECK(!coded.empty() && coded.size() <= 1 + size_t {w} * h * 4);
		// Into the same place of another picture: the rest of it stays.
		Picture back(p.width, p.height), want(p.width, p.height);
		for (uint32_t row = 0; row < h; row++) {
			std::memcpy(want.At(x, y + row), p.At(x, y + row), size_t {w} * 4);
		}
		const size_t stride = size_t {p.width} * 4;
		CHECK(DecodeOverlay(coded, w, h, back.At(x, y), stride) && back == want);
		// Something else never writes outside of it. What it has to say about it is only seen with a sanitizer.
		const auto outside = [&] {
			for (uint32_t row = 0; row < p.height; row++) {
				for (uint32_t column = 0; column < p.width; column++) {
					uint32_t   pixel = 0;
					const bool in    = column >= x && column < x + w && row >= y && row < y + h;
					std::memcpy(&pixel, back.At(column, row), 4);
					if (!in && pixel != 0) {
						return true;
					}
				}
			}
			return false;
		};
		CHECK(!DecodeOverlay(std::span<const uint8_t>(coded).first(coded.size() - 1), w, h, back.At(x, y), stride));
		coded.push_back(0);
		CHECK(!DecodeOverlay(coded, w, h, back.At(x, y), stride));
		for (int n = 0; n < 5; n++) {
			coded[dice.Below(static_cast<uint32_t>(coded.size()))] = static_cast<uint8_t>(dice.Next());
			DecodeOverlay(coded, w, h, back.At(x, y), stride);
		}
		CHECK(!outside());
	}
	Picture p(10, 10);
	Bytes   room(OverlayCodeRoom(10, 10));
	CHECK(EncodeOverlay(p.rgba.data(), 40, 10, 10, std::span<uint8_t>(room).first(room.size() - 1)) == 0);
	CHECK(EncodeOverlay(p.rgba.data(), 39, 10, 10, room) == 0 && EncodeOverlay(p.rgba.data(), 40, 0, 10, room) == 0 && EncodeOverlay(nullptr, 40, 10, 10, room) == 0);
	CHECK(!DecodeOverlay({}, 10, 10, p.rgba.data(), 40) && !DecodeOverlay(room, 10, 10, p.rgba.data(), 39));
}

bool HeadGoes(const OverlayHead& head) {
	std::array<uint8_t, MAX_CONTROL> message {};
	OverlayHead                      back;
	const size_t                     size = WriteOverlayHead(head, message);
	return size != 0 && ReadOverlayHead(std::span<const uint8_t>(message).first(size), back) && back == head;
}

void Messages() {
	const OverlayHead right {.number = 7, .width = 1920, .height = 1080, .x = 100, .y = 50, .part_width = 1820, .part_height = 1030, .coded_bytes = 12345, .wants_input = true};
	CHECK(HeadGoes(right) && HeadGoes({.number = 1}));
	CHECK(HeadGoes({.number = 1, .width = 1920, .height = 1080, .wants_input = true})); // only that
	CHECK(HeadGoes({.number = 1, .width = 4096, .height = 2304, .part_width = 4096, .part_height = 2304, .coded_bytes = 1 + 4096 * 2304 * 4}));
	const auto with = [&](auto change) {
		OverlayHead h = right;
		change(h);
		return HeadGoes(h);
	};
	CHECK(!with([](auto& h) { h.number = 0; }) && !with([](auto& h) { h.width = 0; }) && !with([](auto& h) { h.height = 0; }));
	CHECK(!with([](auto& h) { h.width = 4097; }) && !with([](auto& h) { h.height = 4097; }) && !with([](auto& h) { h.width = 4096, h.height = 2305; }));
	CHECK(!with([](auto& h) { h.x = 101; }) && !with([](auto& h) { h.y = 51; }) && !with([](auto& h) { h.x = 1920; }) && !with([](auto& h) { h.y = UINT32_MAX; }));
	CHECK(!with([](auto& h) { h.part_width = UINT32_MAX; }) && !with([](auto& h) { h.part_height = 1031; }) && !with([](auto& h) { h.part_width = 0; }));
	CHECK(!with([](auto& h) { h.part_height = 0; }) && !with([](auto& h) { h.coded_bytes = 0; }) && !with([](auto& h) { h.coded_bytes = 2 + 1820 * 1030 * 4; }));
	// The performance figures' own place.
	const auto place = [&](const OverlayArea& area) { return with([&](auto& h) { h.apart = area; }); };
	CHECK(place({0, 0, 1920, 1080}) && place({1919, 1079, 1, 1}) && place({10, 800, 900, 280, OverlayAt::LeftHand}) && place({10, 800, 900, 280, OverlayAt::RightSleeve, MAX_FIGURES_MM}) && HeadGoes({.number = 1, .width = 20, .height = 10, .apart = {1, 2, 3, 4}}));
	CHECK(!place({0, 0, 1921, 1}) && !place({1, 0, 1920, 1}) && !place({0, 1, 1, 1080}) && !place({1920, 0, 1, 1}) && !place({0, 1080, 1, 1}) && !place({5, 5, 5, 0}) && !place({2, 0, UINT32_MAX, 1}) && !place({0, 2, 1, UINT32_MAX}));
	CHECK(!place({10, 800, 900, 280, OverlayAt::LeftHand, MAX_FIGURES_MM + 1}) && !place({0, 0, 0, 0, OverlayAt::InView, 200}));
	CHECK(!place({1, 0, 0, 0}) && !place({0, 0, 0, 5}) && !place({0, 0, 0, 0, OverlayAt::LeftHand}) && !HeadGoes({.number = 1, .apart = {1, 2, 3, 4}}));
	{ // Without one it is not written: what an app gets that has not asked for it is byte for byte as before.
		std::array<uint8_t, MAX_CONTROL> plain {}, more {};
		auto                             h = right;
		const size_t                     size = WriteOverlayHead(h, plain);
		h.apart                               = {1, 2, 3, 4};
		CHECK(WriteOverlayHead(h, more) > size);
	}
	CHECK(!HeadGoes({.number = 1, .wants_input = true}) && !HeadGoes({.number = 1, .width = 10, .height = 10, .x = 1}));

	// The reader has to see it by itself, whoever wrote it: every byte of a right one changed, and every shorter one.
	std::array<uint8_t, MAX_CONTROL> message {};
	auto                             both = right;
	both.apart                            = {10, 800, 900, 280, OverlayAt::RightHand, 240};
	const size_t                     size = WriteOverlayHead(both, message);
	OverlayHead                      h;
	for (size_t i = 0; i < size; i++) {
		CHECK(!ReadOverlayHead(std::span<const uint8_t>(message).first(i), h) && h == OverlayHead {});
		for (uint32_t v = 0; v < 256; v++) {
			auto changed = message;
			changed[i]   = static_cast<uint8_t>(v);
			if (ReadOverlayHead(std::span<const uint8_t>(changed).first(size), h)) {
				CHECK(h.number != 0 && (h.width == 0 || (h.x + h.part_width <= h.width && h.y + h.part_height <= h.height && uint64_t {h.width} * h.height <= MAX_OVERLAY_PIXELS)));
				CHECK(h.coded_bytes <= 1 + uint64_t {h.part_width} * h.part_height * 4);
				CHECK(h.apart.at < OverlayAt::Count && uint64_t {h.apart.x} + h.apart.width <= h.width && uint64_t {h.apart.y} + h.apart.height <= h.height);
			}
		}
	}
	const Bytes  most(OVERLAY_PIECE_BYTES, 5);
	OverlayPiece piece;
	const size_t whole = WriteOverlayPiece({3, 77, most}, message);
	CHECK(whole <= MAX_CONTROL && ReadOverlayPiece(std::span<const uint8_t>(message).first(whole), piece) && piece.number == 3 && piece.offset == 77 &&
	      std::ranges::equal(piece.bytes, most));
	CHECK(WriteOverlayPiece({0, 0, most}, message) == 0 && WriteOverlayPiece({1, 0, {}}, message) == 0 && WriteOverlayPiece({1, 0, Bytes(OVERLAY_PIECE_BYTES + 1)}, message) == 0);
	CHECK(!ReadOverlayPiece(std::span<const uint8_t>(message).first(100), piece) && piece.number == 0);
}

// Both ends, and somebody at the app's who draws.
struct Ends {
	OverlaySender   host;
	OverlayReceiver app;
	Picture         shown;               // by the one who draws
	bool            wants_input = false; // as he knows it
	Bytes           room;

	OverlayReceiver::Got Send(OverlayHead head, std::span<const uint8_t> coded) {
		std::array<uint8_t, MAX_CONTROL> message {};
		auto                             last = OverlayReceiver::Got::Nothing;
		head.coded_bytes                      = static_cast<uint32_t>(coded.size());
		CHECK(host.Begin(head, coded));
		while (const size_t size = host.Next(message)) {
			const auto got = app.Receive(std::span<const uint8_t>(message).first(size));
			last           = got == OverlayReceiver::Got::Nothing ? last : got;
		}
		CHECK(host.Done());
		return last;
	}
	OverlayReceiver::Got SendPart(Picture& p, uint32_t x, uint32_t y, uint32_t w, uint32_t h, bool wants) {
		return Send({.width = p.width, .height = p.height, .x = x, .y = y, .part_width = w, .part_height = h, .wants_input = wants}, Encoded(p, x, y, w, h));
	}
	bool Look() {
		OverlayChange c;
		if (!app.Take(room, c)) {
			return false;
		}
		if (c.Bytes() > room.size()) {
			room.resize(c.Bytes());
			OverlayChange same;
			CHECK(app.Take(room, same) && same == c);
		}
		if (c.width != shown.width || c.height != shown.height) {
			shown = Picture(c.width, c.height);
			CHECK(c.width == 0 || (c.part_width == c.width && c.part_height == c.height));
		}
		wants_input = c.wants_input;
		for (uint32_t y = 0; y < c.part_height; y++) {
			std::memcpy(shown.At(c.x, c.y + y), room.data() + size_t {y} * c.part_width * 4, size_t {c.part_width} * 4);
		}
		CHECK(!app.Take(room, c));
		return true;
	}
};

void Changes() {
	using Got = OverlayReceiver::Got;
	Dice dice(9);
	for (int run = 0; run < 40; run++) {
		const bool short_of_memory = run % 4 == 3;
		Ends       ends;
		Picture    menu;
		bool       wants = false, lost = false; // `lost`: there was no memory for the last whole one
		ends.shown = Picture(3, 3); // of a connection before
		CHECK(ends.Look() && ends.shown.width == 0);
		for (int i = 0; i < 300; i++) {
			const uint32_t what = dice.Below(20);
			g_no_memory         = short_of_memory && dice.Below(3) == 0;
			Got got             = Got::Nothing;
			if (what == 0) {
				menu = {};
				wants = lost = false;
				got          = ends.Send({}, {});
				CHECK(got == Got::Change && ends.app.MemoryBytes() == 0);
			} else if (what == 1 || menu.width == 0) {
				menu  = Picture(1 + dice.Below(200), 1 + dice.Below(100));
				wants = dice.Below(2) != 0;
				Draw(menu, 0, 0, menu.width, menu.height, dice);
				got  = ends.SendPart(menu, 0, 0, menu.width, menu.height, wants);
				lost = got == Got::NoRoom;
				CHECK(got == Got::Change || (lost && g_no_memory));
			} else if (what == 2) {
				wants = !wants;
				got   = ends.Send({.width = menu.width, .height = menu.height, .wants_input = wants}, {});
				CHECK(got == (lost ? Got::Nothing : Got::Change));
			} else {
				const uint32_t x = dice.Below(menu.width), y = dice.Below(menu.height), w = 1 + dice.Below(menu.width - x), h = 1 + dice.Below(menu.height - y);
				const bool     whole = w == menu.width && h == menu.height;
				Draw(menu, x, y, w, h, dice);
				got  = ends.SendPart(menu, x, y, w, h, wants);
				CHECK(got == Got::Change || (got == Got::Nothing && lost && !whole) || (got == Got::NoRoom && g_no_memory));
				lost = got == Got::NoRoom || got == Got::Nothing;
			}
			g_no_memory = false;
			CHECK(short_of_memory || !lost);
			if (dice.Below(3) == 0) {
				ends.Look();
				CHECK(ends.shown == (lost ? Picture() : menu) && ends.wants_input == (wants && !lost));
			}
			if (dice.Below(50) == 0) {
				ends.app.TakeAllAgain();
				ends.shown = Picture(ends.shown.width, ends.shown.height);
				ends.Look();
				CHECK(ends.shown == (lost ? Picture() : menu));
			}
		}
	}
	// Until the one with the new size is whole, the last one is shown.
	Ends    ends;
	Picture small(10, 10), large(400, 300);
	Dice    noise(1);
	Draw(small, 0, 0, 10, 10, noise);
	for (uint32_t i = 0; i < 400 * 300; i++) {
		const auto pixel = static_cast<uint32_t>(noise.Next());
		std::memcpy(large.rgba.data() + size_t {i} * 4, &pixel, 4);
	}
	ends.SendPart(small, 0, 0, 10, 10, false);
	ends.Look();
	const Bytes                      coded = Encoded(large, 0, 0, 400, 300);
	std::array<uint8_t, MAX_CONTROL> message {};
	CHECK(ends.host.Begin({.width = 400, .height = 300, .part_width = 400, .part_height = 300, .coded_bytes = static_cast<uint32_t>(coded.size())}, coded));
	CHECK(!ends.host.Begin({}, {})); // one after the other
	int messages = 0;
	while (const size_t size = ends.host.Next(message)) {
		messages++;
		CHECK(ends.app.Receive(std::span<const uint8_t>(message).first(size)) == (ends.host.Done() ? Got::Change : Got::Nothing));
		CHECK(ends.Look() == ends.host.Done() && ends.shown == (ends.host.Done() ? large : small));
	}
	CHECK(messages == 1 + (400 * 300 * 4 + 1 + 4063) / 4064);
}

// What only a broken or a hostile other end sends.
void Broken() {
	using Got = OverlayReceiver::Got;
	std::array<uint8_t, MAX_CONTROL> message {};
	const auto head  = [&](OverlayReceiver& app, const OverlayHead& h) { return app.Receive(std::span<const uint8_t>(message).first(WriteOverlayHead(h, message))); };
	const auto piece = [&](OverlayReceiver& app, uint32_t number, uint32_t offset, size_t size) {
		return app.Receive(std::span<const uint8_t>(message).first(WriteOverlayPiece({number, offset, Bytes(size)}, message)));
	};
	const OverlayHead first {.number = 1, .width = 20, .height = 10, .part_width = 20, .part_height = 10, .coded_bytes = 801};
	const auto        begun = [&] {
		OverlayReceiver app;
		CHECK(head(app, first) == Got::Nothing);
		return app;
	};
	{
		OverlayReceiver app;
		CHECK(app.Receive({}) == Got::Nothing && app.Receive(std::span<const uint8_t>(message).first(WritePing(ControlKind::Ping, 1, message))) == Got::Nothing);
		CHECK(piece(app, 1, 0, 10) == Got::Broken);
	}
	{
		OverlayReceiver app;
		auto            h = first;
		h.number          = 2;
		CHECK(head(app, h) == Got::Broken);
	}
	{
		OverlayReceiver app;
		auto            h = first; // not the whole at the beginning
		h.part_height     = 9;
		h.coded_bytes     = 10;
		CHECK(head(app, h) == Got::Broken);
	}
	{
		auto app = begun();
		CHECK(piece(app, 1, 0, 801) == Got::Change && piece(app, 1, 801, 1) == Got::Broken); // zeros: as they are
	}
	{
		auto app = begun();
		CHECK(piece(app, 1, 0, 802) == Got::Broken);
	}
	{
		auto app = begun();
		CHECK(piece(app, 1, 1, 10) == Got::Broken && piece(app, 2, 0, 10) == Got::Broken);
	}
	{
		auto app = begun();
		CHECK(piece(app, 1, 0, 800) == Got::Nothing && head(app, {.number = 2}) == Got::Broken);
	}
	{ // Bytes that are no picture.
		auto          app = begun();
		OverlayChange change;
		Bytes         wrong(801, 0xff);
		CHECK(app.Receive(std::span<const uint8_t>(message).first(WriteOverlayPiece({1, 0, wrong}, message))) == Got::Broken);
		CHECK(app.Take({}, change) && change == OverlayChange {} && app.MemoryBytes() == 0);
	}
	{ // A kind of ours with something else in it.
		auto app = begun();
		CHECK(app.Receive(std::span<const uint8_t>(message).first(WriteControl(ControlKind::OverlayPiece, message, [](ByteWriter& w) { w.U16(1); }))) == Got::Broken);
	}
	// Any order of messages with small numbers in them.
	Dice dice(4);
	for (int i = 0; i < 3000; i++) {
		OverlayReceiver app;
		uint32_t        number = 1;
		for (int n = 0; n < 30; n++) {
			Got got = Got::Nothing;
			if (dice.Below(2) == 0) {
				OverlayHead h {.number = number, .width = dice.Below(5), .height = 1 + dice.Below(4), .x = dice.Below(3), .y = dice.Below(3), .part_width = 1 + dice.Below(4),
				               .part_height = 1 + dice.Below(4), .coded_bytes = 1 + dice.Below(20)};
				if (dice.Below(2) == 0) {
					h.x = h.y = 0;
					h.part_width = h.width, h.part_height = h.height;
				}
				if (WriteOverlayHead(h, message) == 0) {
					continue;
				}
				got = head(app, h);
				number += got != Got::Broken ? 1 : 0;
			} else {
				Bytes some(1 + dice.Below(20));
				for (auto& b: some) {
					b = static_cast<uint8_t>(dice.Next());
				}
				some[0] = static_cast<uint8_t>(dice.Below(2));
				got     = app.Receive(std::span<const uint8_t>(message).first(WriteOverlayPiece({number - 1 + (number == 1), 0, some}, message)));
			}
			OverlayChange change;
			Bytes         room(5 * 4 * 4);
			app.Take(room, change);
			CHECK(change.width <= 4 && change.Bytes() <= room.size());
		}
	}
}

} // namespace

int main() {
	Code();
	Messages();
	Changes();
	Broken();
	std::printf(g_failed == 0 ? "all checks passed\n" : "%d checks FAILED\n", g_failed);
	return g_failed == 0 ? 0 : 1;
}
