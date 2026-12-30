// The pads' parts one by one, with the time from the test and without SDL's pads or sound.
#include "app/pads/dualSense.h"
#include "app/pads/gamepad.h"
#include "app/pads/keyboardPad.h"
#include "app/pads/motors.h"
#include "app/pads/padForTitle.h"
#include "app/pads/padNumbers.h"
#include "app/pads/pieceBuffer.h"
#include "app/pads/soundPlaces.h"
#include "app/pads/steamPads.h"
#include "app/pads/whichPads.h"
#include "protocol/padSound.h"

#include "pads-check.h"

#include <SDL3/SDL_mouse.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <set>
#include <string>
#include <vector>

#ifdef __linux__
#include <unistd.h>
#endif

using namespace KytyLink;

namespace {

uint8_t Presses(const PadForTitle& pad, PadButton b) {
	return pad.State().presses[static_cast<size_t>(b)];
}

void WhatTheTitleSees() {
	PadForTitle pad;
	pad.Button(PadButton::South, true);
	pad.Triggers({0, 30000});
	pad.Sticks({1000, 0, 0, 0});
	pad.Touch(0, true, 5, 6);
	CHECK(pad.State() == PadState {}); // the pages have it
	pad.ToTitle(true);
	// What is held from before is not a press, and neither is the finger or the trigger; the stick counts at once.
	CHECK(pad.State().held == 0 && pad.State().triggers[1] == 0 && pad.State().sticks[0] == 1000 && !pad.State().touches[0].down);
	pad.Touch(0, true, 7, 8);
	pad.Button(PadButton::South, true);
	CHECK(!pad.State().touches[0].down && pad.State().held == 0);
	pad.Button(PadButton::South, false);
	pad.Triggers({0, 100});
	pad.Touch(0, false, 7, 8);
	CHECK(Presses(pad, PadButton::South) == 0 && pad.State().touches[0].count == 0);
	pad.Button(PadButton::South, true);
	pad.Triggers({0, 30000});
	pad.Touch(0, true, 9, 8);
	pad.Touch(0, true, 10, 8);
	pad.Moved({.at_us = 5, .gyro = {1, 2, 3}});
	CHECK(pad.State().IsHeld(PadButton::South) && Presses(pad, PadButton::South) == 1 && pad.State().triggers[1] == 30000 && pad.State().touches[0].down &&
	      pad.State().touches[0].count == 1 && pad.State().touches[0].x == 10 && pad.State().motion && pad.State().motion->gyro[2] == 3);
	pad.ToTitle(false);
	CHECK(pad.State().held == 0 && pad.State().triggers[1] == 0 && pad.State().sticks[0] == 0 && !pad.State().touches[0].down && !pad.State().motion);
	CHECK(Presses(pad, PadButton::South) == 1);

	// Another connection counts from 0, and what is held is none of its presses.
	pad.ToTitle(true);
	pad.Button(PadButton::South, false);
	pad.Button(PadButton::South, true);
	pad.Has(PadState::Battery {.percent = 40});
	pad.Restart();
	CHECK(pad.State().held == 0 && Presses(pad, PadButton::South) == 0 && pad.State().battery && pad.State().sticks[0] == 1000);
	pad.Button(PadButton::South, false);
	pad.Button(PadButton::South, true);
	CHECK(Presses(pad, PadButton::South) == 1);
	pad.Button(static_cast<PadButton>(200), true);
	pad.Touch(7, true, 0, 0);
}

void Chord() {
	const auto shoulders = [](PadForTitle& pad) {
		pad.Button(PadButton::LeftShoulder, true);
		pad.Button(PadButton::RightShoulder, true);
	};
	PadForTitle pad;
	pad.ToTitle(true);
	shoulders(pad);
	CHECK(pad.State().IsHeld(PadButton::LeftShoulder) && !pad.TakeChord());
	pad.Button(PadButton::Back, true);
	CHECK(pad.TakeChord() && !pad.TakeChord());
	CHECK(pad.State().held == 0 && Presses(pad, PadButton::Back) == 0); // Share never gets to the title, and the rest is let go
	pad.Button(PadButton::Start, true); // so the emulator does not see Share and Options, though the player holds both
	CHECK(pad.State().IsHeld(PadButton::Start) && !pad.State().IsHeld(PadButton::Back));
	pad.Button(PadButton::Back, false);
	CHECK(Presses(pad, PadButton::Back) == 0);

	// The emulator's own ones stay its own.
	for (const PadButton first: {PadButton::Start, PadButton::Guide}) {
		PadForTitle other;
		other.ToTitle(true);
		shoulders(other);
		other.Button(first, true);
		other.Button(PadButton::Back, true);
		CHECK(!other.TakeChord() && other.State().IsHeld(first) && other.State().IsHeld(PadButton::Back));
	}
	// Share first: it is Share.
	PadForTitle last;
	last.ToTitle(true);
	last.Button(PadButton::Back, true);
	shoulders(last);
	CHECK(!last.TakeChord() && last.State().IsHeld(PadButton::Back));
	PadForTitle pages;
	shoulders(pages);
	pages.Button(PadButton::Back, true);
	CHECK(!pages.TakeChord());
}

PadIdentity Who(const std::string& name) {
	PadIdentity who = {};
	std::copy_n(name.begin(), std::min(name.size(), who.size() - 1), who.begin());
	return who;
}

void Numbers() {
	PadNumbers numbers;
	CHECK(numbers.Take(Who("a")) == 0 && numbers.Take(Who("b")) == 1 && numbers.Take(Who("c")) == 2);
	numbers.Free(1);
	CHECK(numbers.Take(Who("d")) == 3); // not the one that has just become free
	CHECK(numbers.Take(Who("b")) == 1); // but it is its own
	numbers.Free(2);
	numbers.Free(0);
	for (uint8_t i = 4; i < MAX_PADS; i++) {
		CHECK(numbers.Take(Who("x" + std::to_string(i))) == i);
	}
	CHECK(numbers.Take(Who("y")) == 2); // the one that is free for longer
	CHECK(numbers.Take(Who("c")) == 0); // its own has another one now
	CHECK(numbers.Take(Who("z")) == MAX_PADS);
	numbers.Free(MAX_PADS);
	numbers.Free(5);
	numbers.Free(5);
	CHECK(numbers.Take(Who("z")) == 5 && numbers.Take(Who("z")) == MAX_PADS);
	// Two of a kind that cannot be told apart have a number each.
	PadNumbers twins;
	CHECK(twins.Take(Who("t")) == 0 && twins.Take(Who("t")) == 1);
	// One that is kept for somebody who may never come changes nobody else's.
	PadNumbers kept;
	CHECK(kept.TakeLast(Who("headset")) == MAX_PADS - 1);
	for (uint8_t i = 0; i < MAX_PADS - 1; i++) {
		CHECK(kept.Take(Who("x" + std::to_string(i))) == i);
	}
	CHECK(kept.Take(Who("y")) == MAX_PADS);
}

void Which() {
	const PadSeen dualsense {PadWay::Direct, 0x054c, 0x0ce6}, steams {PadWay::SteamInput, 0x054c, 0x0ce6};
	const PadSeen xbox {PadWay::Direct, 0x045e, 0x0b12}, nameless {PadWay::SteamInput, VALVE, STEAM_VIRTUAL_PAD};
	const auto    used = [](std::vector<PadSeen> all, PadWay chosen) {
        std::string s;
        for (size_t i = 0; i < all.size(); i++) {
            s += IsUsed(i, all, chosen) ? '1' : '0';
        }
        return s;
	};
	CHECK(used({dualsense, steams}, PadWay::Direct) == "10" && used({dualsense, steams}, PadWay::SteamInput) == "01");
	CHECK(used({dualsense, xbox}, PadWay::Direct) == "11" && used({dualsense, xbox}, PadWay::SteamInput) == "11"); // no Steam: they are used all the same
	CHECK(used({steams}, PadWay::Direct) == "1");
	CHECK(used({dualsense, steams, xbox}, PadWay::SteamInput) == "011");
	CHECK(used({dualsense, xbox, nameless, nameless}, PadWay::Direct) == "1100" && used({dualsense, xbox, nameless, nameless}, PadWay::SteamInput) == "0011");
	CHECK(used({nameless}, PadWay::Direct) == "1");
	// In a headset one without a name may be the headset's own controllers, which are read there already. It does not stand for a real pad either.
	const auto in_headset = [](size_t which, std::vector<PadSeen> all, PadWay chosen) { return IsUsed(which, all, chosen, true); };
	CHECK(!in_headset(0, {nameless}, PadWay::Direct) && !in_headset(0, {nameless}, PadWay::SteamInput));
	CHECK(in_headset(0, {dualsense, nameless}, PadWay::SteamInput) && !in_headset(1, {dualsense, nameless}, PadWay::SteamInput));
	CHECK(!in_headset(0, {dualsense, steams}, PadWay::SteamInput) && in_headset(1, {dualsense, steams}, PadWay::SteamInput));
}

void Turning() {
	PadEffects e {.low_motor = 1000, .high_motor = 2000, .haptics = {{{0.5f, 40}, {0.25f, 400}}}};
	CHECK((MotorsFor(e, false) == Motors {1000, 2000}));
	CHECK((MotorsFor(e, true) == Motors {32768, 16384}));
	std::swap(e.haptics[0], e.haptics[1]);
	CHECK((MotorsFor(e, true) == Motors {32768, 16384})); // whichever side
	e.haptics = {{{1, 0}, {}}};
	CHECK((MotorsFor(e, true) == Motors {65535, 65535}));
	e.haptics = {{{1, 140}, {}}};
	const Motors half = MotorsFor(e, true);
	CHECK(half.low > 32000 && half.low < 33500 && half.high > 32000 && half.high < 33500);
	CHECK((MotorsFor({}, true) == Motors {}));
}

using Report = std::array<uint8_t, DUALSENSE_EFFECT>;

std::vector<Report> All(DualSenseEffects& pad, uint64_t now, const DualSenseWish& wish) {
	std::vector<Report> all;
	for (Report r; pad.Next(now, wish, r) && all.size() < 5;) {
		all.push_back(r);
	}
	return all;
}

// Every byte but these is zero.
bool Only(const Report& r, std::vector<std::pair<size_t, int>> bytes) {
	Report wanted = {};
	for (const auto& [at, value]: bytes) {
		wanted[at] = static_cast<uint8_t>(value);
	}
	return r == wanted;
}

void DualSenseReports() {
	CHECK(IsDualSense(0x054c, 0x0ce6) && IsDualSense(0x054c, 0x0df2) && !IsDualSense(0x054c, 0x09cc) && !IsDualSense(0x045e, 0x0ce6));
	DualSenseEffects pad(true, 1);
	DualSenseWish    wish;
	CHECK(All(pad, 0, wish).empty()); // it is left as it is

	wish.motors = {0x8000, 0x4000};
	auto all    = All(pad, 0, wish);
	CHECK(all.size() == 2 && Only(all[0], {{0, 0x02}}) && Only(all[1], {{0, 0x02}, {2, 0x40}, {3, 0x80}, {38, 0x04}}));
	CHECK(All(pad, 999999, wish).empty() && All(pad, 1000000, wish).size() == 1 && All(pad, 1000000, wish).empty());

	// Another thing changes while it turns: it goes on turning, and nothing else is touched.
	wish.triggers[0] = {.size = 11, .bytes = {0x21, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}};
	all              = All(pad, 1000000, wish);
	CHECK(all.size() == 1 && Only(all[0], {{0, 0x02 | 0x08}, {2, 0x40}, {3, 0x80}, {38, 0x04}, {21, 0x21}, {22, 1}, {23, 2}, {24, 3}, {25, 4}, {26, 5},
	                                       {27, 6}, {28, 7}, {29, 8}, {30, 9}, {31, 10}}));
	wish.motors = {};
	all         = All(pad, 1000000, wish);
	CHECK(all.size() == 1 && Only(all[0], {})); // that stops them, and the waveform is heard again
	wish.triggers[1] = {.size = 16, .bytes = {0x26, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 9, 9, 9, 9, 9}}; // more than it takes does not get into the next one's place
	all              = All(pad, 1000000, wish);
	CHECK(all.size() == 1 && all[0][0] == 0x04 && all[0][10] == 0x26 && all[0][20] == 1 && all[0][21] == 0);
	wish.triggers = {};
	all           = All(pad, 1000000, wish);
	CHECK(all.size() == 1 && Only(all[0], {{0, 0x0c}, {10, 0x05}, {21, 0x05}}));

	wish.light = std::array<uint8_t, 3> {1, 2, 3};
	CHECK(Only(All(pad, 1000000, wish).at(0), {{1, 0x04}, {44, 1}, {45, 2}, {46, 3}}));
	// Said again, but not the trigger.
	wish.triggers[0] = {.size = 11, .bytes = {0x21}};
	CHECK(All(pad, 1000000, wish).size() == 1 && All(pad, 1999999, wish).empty());
	all = All(pad, 2000000, wish);
	CHECK(all.size() == 1 && Only(all[0], {{1, 0x04}, {44, 1}, {45, 2}, {46, 3}}));
	wish.triggers = {};
	CHECK(All(pad, 2000000, wish).size() == 1);
	wish.light.reset();
	CHECK(Only(All(pad, 1000000, wish).at(0), {{1, 0x04}, {44, 0x40}})); // player 2's red
	CHECK(All(pad, 9000000, wish).empty());
	wish.player_lights = uint8_t {0x11};
	wish.mute_light    = MuteLight::Breathing;
	CHECK(Only(All(pad, 1000000, wish).at(0), {{1, 0x11}, {43, 0x31}, {8, 2}}));
	wish.player_lights.reset();
	wish.mute_light.reset();
	CHECK(Only(All(pad, 1000000, wish).at(0), {{1, 0x11}, {43, 0x2a}}));

	wish.sound = PadSoundTo::Speaker;
	CHECK(Only(All(pad, 1000000, wish).at(0), {{0, 0xa0}, {1, 0x80}, {5, 0x64}, {7, 0x30}, {37, 0x02}}));
	wish.sound = PadSoundTo::Headphones;
	CHECK(Only(All(pad, 1000000, wish).at(0), {{0, 0x90}, {4, 0x7f}}));

	DualSenseEffects old(false, 0);
	wish        = {};
	wish.motors = {0xffff, 0x4000};
	all         = All(old, 0, wish);
	CHECK(all.size() == 2 && Only(all[1], {{0, 0x03}, {2, 0x20}, {3, 0x7f}}));

	std::array<uint8_t, 64> from = {0x01};
	CHECK(HasHeadphones(from) == false);
	from[54] = 0x09;
	CHECK(HasHeadphones(from) == true && !HasHeadphones(std::span<const uint8_t>(from).first(63)));
	from[0] = 0x31;
	CHECK(!HasHeadphones(from));
}

void Devices() {
	const BoxId                    a {1}, b {2}, none {};
	const std::array<BoxId, 2>     two {a, b}, two_unknown {};
	const std::array<BoxId, 1>     one {a}, one_unknown {};
	const std::vector<SoundDevice> devices {{.id = 10, .channels = 2, .box = {9}},
	                                        {.id = 11, .channels = 4, .like_pad = true, .box = b},
	                                        {.id = 12, .channels = 4, .like_pad = true, .box = a},
	                                        {.id = 13, .recording = true, .channels = 2, .like_pad = true, .box = a}};
	CHECK(DeviceOf(0, two, devices, false) == 12 && DeviceOf(1, two, devices, false) == 11);
	CHECK(DeviceOf(0, two, devices, true) == 13 && DeviceOf(1, two, devices, true) == 0);
	CHECK(DeviceOf(0, two_unknown, devices, false) == 0 && DeviceOf(0, one_unknown, devices, false) == 0); // two of them: no guess

	// The system does not say what belongs together: only one of each will do.
	const std::vector<SoundDevice> unknown {{.id = 20, .channels = 6}, {.id = 21, .channels = 4, .like_pad = true}, {.id = 22, .channels = 4}};
	CHECK(DeviceOf(0, one_unknown, unknown, false) == 21 && DeviceOf(0, one, unknown, false) == 21);
	CHECK(DeviceOf(0, two_unknown, unknown, false) == 0 && DeviceOf(1, two_unknown, unknown, false) == 0);
	// It does say it, and this one is another pad's, of which there is no pad here.
	CHECK(DeviceOf(0, one, std::vector<SoundDevice> {{.id = 30, .channels = 4, .like_pad = true, .box = b}}, false) == 0);
	// The right one, but set to stereo: no waveform. A loudspeaker with four channels is no pad.
	CHECK(DeviceOf(0, one, std::vector<SoundDevice> {{.id = 31, .channels = 2, .like_pad = true, .box = a}}, false) == 0);
	CHECK(DeviceOf(0, one_unknown, std::vector<SoundDevice> {{.id = 32, .channels = 4, .box = none}}, false) == 0);
	CHECK(DeviceOf(0, one, std::vector<SoundDevice> {{.id = 33, .channels = 4, .box = a}, {.id = 34, .channels = 4, .box = a}}, false) == 0);
}

void Keyboard() {
	KeyboardPad keys;
	keys.Key(SDL_SCANCODE_SPACE, true);
	CHECK(!keys.Used()); // in the pages
	keys.ToTitle(true);
	keys.Key(SDL_SCANCODE_SPACE, false);
	keys.MouseMoved(5, 5);
	CHECK(!keys.Used());
	keys.Key(SDL_SCANCODE_SPACE, true);
	CHECK(keys.Used() && keys.Pad().State().IsHeld(PadButton::South) && Presses(keys.Pad(), PadButton::South) == 1);
	keys.Key(SDL_SCANCODE_W, true);
	CHECK(keys.Pad().State().sticks[0] == 0 && keys.Pad().State().sticks[1] == -32767);
	keys.Key(SDL_SCANCODE_D, true);
	CHECK(keys.Pad().State().sticks[0] > 23000 && keys.Pad().State().sticks[0] < 23300 && keys.Pad().State().sticks[1] < -23000);
	keys.Key(SDL_SCANCODE_A, true); // both ways: neither
	CHECK(keys.Pad().State().sticks[0] == 0);
	keys.MouseButton(SDL_BUTTON_LEFT, true);
	CHECK(keys.Pad().State().triggers == (std::array<uint16_t, 2> {0, 32767}));
	keys.MouseButton(SDL_BUTTON_LEFT, false);
	keys.MouseButton(SDL_BUTTON_MIDDLE, true);
	CHECK(keys.Pad().State().triggers == (std::array<uint16_t, 2> {0, 0}));

	// The mouse to the right, some 1000 pixels in a second, told each 8 ms; it rests, and so does the stick.
	uint64_t now = 1000000;
	keys.Tick(now);
	for (int i = 0; i < 100; i++) {
		if (i % 8 == 0) {
			keys.MouseMoved(8, 0);
		}
		keys.Tick(now += 1000);
	}
	const auto fast = keys.Pad().State().sticks;
	CHECK(fast[2] > 21000 && fast[2] < 25000 && fast[3] == 0);
	keys.MouseMoved(0, -10000);
	keys.Tick(now += 8000);
	CHECK(keys.Pad().State().sticks[3] < -32000);
	for (int i = 0; i < 300; i++) {
		keys.Tick(now += 1000);
	}
	CHECK(keys.Pad().State().sticks[2] == 0 && keys.Pad().State().sticks[3] == 0);
	keys.LetGo();
	CHECK(!keys.Used() && keys.Pad().State() == PadState {});
	keys.Key(SDL_SCANCODE_RETURN, true);
	CHECK(keys.Used());

	// Each key does one thing, and the page has a word or two for each.
	const auto            rows = KeyboardPad::Layout();
	std::set<std::string> does, by;
	for (const auto& row: rows) {
		CHECK(!row.does.empty() && !row.key.empty() && row.does.size() <= 12 && row.key.size() <= 14);
		does.insert(row.does);
		by.insert(row.key);
	}
	CHECK(does.size() == rows.size() && by.size() == rows.size() && rows.size() == 21);
}

void Batteries() {
	CHECK(!BatteryOf(SDL_POWERSTATE_UNKNOWN, 0) && !BatteryOf(SDL_POWERSTATE_NO_BATTERY, 100) && !BatteryOf(SDL_POWERSTATE_ERROR, -1));
	CHECK((BatteryOf(SDL_POWERSTATE_CHARGING, 65) == PadState::Battery {65, true}) && (BatteryOf(SDL_POWERSTATE_ON_BATTERY, 5) == PadState::Battery {5, false}));
	CHECK((BatteryOf(SDL_POWERSTATE_CHARGED, 101) == PadState::Battery {100, false}));
}

// A tone in pieces of a format, by the time of the title.
class Tone {
public:
	Tone(SoundFormat format, double hz, double strength = 0.5): m_format(format), m_hz(hz), m_strength(strength) {}

	std::vector<uint8_t> Next() {
		std::vector<uint8_t> piece;
		for (int i = 0; i < m_format.frames; i++, m_at++) {
			const auto x = static_cast<int16_t>(std::lround(std::sin(2 * std::numbers::pi * m_hz * m_at / m_format.rate) * m_strength * 32767));
			for (int c = 0; c < m_format.channels; c++) {
				piece.push_back(static_cast<uint8_t>(x & 0xff));
				piece.push_back(static_cast<uint8_t>(x >> 8 & 0xff));
			}
		}
		return piece;
	}

private:
	SoundFormat m_format;
	double      m_hz;
	double      m_strength;
	int         m_at = 0;
};

struct Played {
	std::vector<float> left;
	size_t             first = SIZE_MAX; // the first frame that was not silent
	int                gaps  = 0;        // runs of more than 1 ms of silence after it, and before the last sound
};

// `run`: how much faster the title's clock runs than the device's.
Played Play(SoundFormat format, double hz, int pieces, uint32_t request, double run = 0) {
	PieceBuffer        buffer;
	Tone               tone(format, hz);
	Played             out;
	std::vector<float> asked(size_t {request} * 2);
	const double       piece_us = 1e6 * format.frames / format.rate / (1 + run), ask_us = 1e6 * request / 48000;
	const double       end = pieces * piece_us + 200000;
	double             next_piece = 0, next_ask = ask_us * 0.37;
	for (int put = 0; next_ask < end;) {
		if (put < pieces && next_piece <= next_ask) {
			buffer.Put(1000000 + static_cast<uint64_t>(next_piece), format, tone.Next());
			next_piece += piece_us;
			put++;
			continue;
		}
		buffer.Take(1000000 + static_cast<uint64_t>(next_ask), asked);
		for (size_t i = 0; i < asked.size(); i += 2) {
			out.left.push_back(asked[i]);
		}
		next_ask += ask_us;
	}
	size_t last = 0, silent = 0;
	for (size_t i = 0; i < out.left.size(); i++) {
		if (std::abs(out.left[i]) > 1e-4f) {
			out.first = std::min(out.first, i);
			out.gaps += last != 0 && silent > 48 ? 1 : 0;
			last   = i;
			silent = 0;
		} else {
			silent++;
		}
	}
	return out;
}

void Pieces() {
	for (const uint32_t request: {128u, 256u, 480u, 1024u}) {
		for (const SoundFormat& format: {PAD_WAVEFORM_FORMAT, PAD_SPEAKER_FORMAT, PAD_HEADPHONES_FORMAT}) {
			const Played   p     = Play(format, 170, 600, request);
			const uint32_t piece = format.frames * 48000u / format.rate;
			// All of it, as strong as it was, without a hole, and no later than a request, a piece and the time to the next request.
			float most = 0;
			for (const float x: p.left) {
				most = std::max(most, std::abs(x));
			}
			CHECK(p.gaps == 0 && most > 0.49f && most < 0.51f);
			CHECK(p.first != SIZE_MAX && p.first <= 2 * request + piece + 150);
		}
	}
	// A knock of one piece is felt, whole.
	const Played knock = Play(PAD_WAVEFORM_FORMAT, 190, 1, 480);
	const auto   sum   = [](const Played& p) {
        double s = 0;
        for (const float x: p.left) {
            s += std::abs(x);
        }
        return s;
	};
	CHECK(knock.first != SIZE_MAX && sum(knock) > 60 && sum(knock) < 100); // 256 frames of 0.5 * 2 / pi
	// Clocks that run apart, a minute of it: 0.05 % is a lot for two crystals.
	for (const double run: {-0.0005, 0.0005}) {
		CHECK(Play(PAD_SPEAKER_FORMAT, 440, 11250, 480, run).gaps == 0);
	}

	// Nobody asks: it does not grow. And what makes no sense changes nothing.
	PieceBuffer          buffer;
	Tone                 tone(PAD_SPEAKER_FORMAT, 440);
	std::array<float, 8> few = {};
	for (int i = 0; i < 10000; i++) {
		buffer.Put(1000000, PAD_SPEAKER_FORMAT, tone.Next());
	}
	std::vector<float> much(48000 * 2);
	buffer.Take(2000000, much);
	size_t loud = 0;
	for (const float x: much) {
		loud += std::abs(x) > 1e-4f ? 1 : 0;
	}
	CHECK(loud / 2 < 48000 / 20 && loud != 0);
	buffer.Put(3000000, PAD_SPEAKER_FORMAT, tone.Next());
	buffer.Clear();
	buffer.Put(3000000, {.rate = 0, .frames = 4}, std::vector<uint8_t>(16, 1));
	buffer.Put(3000000, {.channels = 7, .frames = 4}, std::vector<uint8_t>(56, 1));
	buffer.Take(4000000, few);
	CHECK(std::ranges::all_of(few, [](float x) { return x == 0; }));
}

// Controllers that the system lists and does not let this user open: made-up folders in place of /sys/class/hidraw and /dev.
void Rights() {
#ifdef __linux__
	namespace fs     = std::filesystem;
	const fs::path root = fs::temp_directory_path() / ("kytylink-rights-" + std::to_string(getpid()));
	const fs::path listed = root / "listed", devices = root / "dev";
	fs::remove_all(root);
	fs::create_directories(devices);
	CHECK(!MayNotOpenSteamPad(listed, devices)); // no such list
	const auto add = [&](const std::string& name, const std::string& uevent, bool may, bool there = true) {
		fs::create_directories(listed / name / "device");
		std::ofstream(listed / name / "device" / "uevent") << uevent;
		if (there) {
			std::ofstream(devices / name) << "x";
			fs::permissions(devices / name, may ? fs::perms::owner_read | fs::perms::owner_write : fs::perms::none);
		}
	};
	const auto of = [](const char* id) { return std::string("DRIVER=hid-generic\nHID_ID=") + id + "\nHID_NAME=Made up\n"; };
	if (geteuid() == 0) {
		std::printf("rights: not looked at, root may open everything\n");
		return;
	}
	add("hidraw0", of("0003:0000054C:00000CE6"), false);
	add("hidraw1", of("0003:000028DE:00001100"), false); // Valve's too, and no controller
	add("hidraw2", "nothing", false);
	fs::create_directories(listed / "hidraw3");
	add("hidraw4", of("0003:000028DE:00001304"), false, false); // it is listed, and has no device here: rights would not help
	CHECK(!MayNotOpenSteamPad(listed, devices));
	add("hidraw5", of("0003:000028DE:00001304"), false);
	CHECK(MayNotOpenSteamPad(listed, devices));
	add("hidraw6", of("0003:000028DE:00001304"), true); // one of its several can be opened
	CHECK(!MayNotOpenSteamPad(listed, devices));
	add("hidraw7", of("0005:000028DE:00001303"), false); // another controller, by Bluetooth
	CHECK(MayNotOpenSteamPad(listed, devices));
	add("hidraw7", of("0005:000028DE:00001303"), true);
	CHECK(!MayNotOpenSteamPad(listed, devices));
	fs::remove_all(root);
#else
	CHECK(!MayNotOpenSteamPad()); // no other system has such rights
#endif
}

} // namespace

int main() {
	NoErrorWindows();
	WhatTheTitleSees();
	Chord();
	Numbers();
	Which();
	Turning();
	DualSenseReports();
	Devices();
	Keyboard();
	Batteries();
	Rights();
	Pieces();
	return Result();
}
