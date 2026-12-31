// The pads' parts one by one, with the time from the test and without SDL's pads or sound.
#include "app/pads/dualSense.h"
#include "app/pads/fingerMouse.h"
#include "app/pads/gamepad.h"
#include "app/pads/gripStream.h"
#include "app/pads/gyroAim.h"
#include "app/pads/keyboardPad.h"
#include "app/pads/motionWatch.h"
#include "app/pads/motors.h"
#include "app/pads/padForTitle.h"
#include "app/pads/padNumbers.h"
#include "app/pads/pieceBuffer.h"
#include "app/pads/screenFingers.h"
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
#include <limits>
#include <numbers>
#include <optional>
#include <random>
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
	const auto    used = [](std::vector<PadSeen> all, PadWay chosen, Nameless of_steam = Nameless::Full) {
        std::string s;
        for (size_t i = 0; i < all.size(); i++) {
            s += IsUsed(i, all, chosen, of_steam) ? '1' : '0';
        }
        return s;
	};
	CHECK(used({dualsense, steams}, PadWay::Direct) == "10" && used({dualsense, steams}, PadWay::SteamInput) == "01");
	CHECK(used({dualsense, xbox}, PadWay::Direct) == "11" && used({dualsense, xbox}, PadWay::SteamInput) == "11"); // no Steam: they are used all the same
	CHECK(used({steams}, PadWay::Direct) == "1");
	CHECK(used({dualsense, steams, xbox}, PadWay::SteamInput) == "011");
	CHECK(used({dualsense, xbox, nameless, nameless}, PadWay::Direct) == "1100" && used({dualsense, xbox, nameless, nameless}, PadWay::SteamInput) == "0011");
	CHECK(used({nameless}, PadWay::Direct) == "1");
	// Steam runs and has not started the app: what it makes of the pads belongs to its own pages, and says nothing here. It is better than none, and no more.
	CHECK(used({dualsense, nameless}, PadWay::SteamInput) == "01" && used({dualsense, nameless}, PadWay::SteamInput, Nameless::Alone) == "10");
	CHECK(used({nameless, dualsense, xbox}, PadWay::SteamInput, Nameless::Alone) == "011" && used({nameless, xbox}, PadWay::Direct, Nameless::Alone) == "01");
	CHECK(used({nameless, nameless}, PadWay::Direct, Nameless::Alone) == "11" && used({nameless}, PadWay::SteamInput, Nameless::Alone) == "1");
	CHECK(used({dualsense, steams, nameless}, PadWay::SteamInput, Nameless::Alone) == "010" && used({dualsense, steams, nameless}, PadWay::Direct, Nameless::Alone) == "100");
	// In a headset one without a name may be the headset's own controllers, which are read there already. It does not stand for a real pad either.
	const auto in_headset = [](size_t which, std::vector<PadSeen> all, PadWay chosen) { return IsUsed(which, all, chosen, Nameless::Never); };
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

// ---- The grips of Valve's controller of 2026: what is sent, with the time from the test

float FromMuLaw(uint8_t code) {
	const int turned = ~code & 0xff, octave = turned >> 4 & 7;
	const int size   = ((((turned & 0x0f) << 3) + 132) << octave) - 132;
	return static_cast<float>((turned & 0x80) != 0 ? -size : size) / 32768;
}

void MuLawCodes() {
	CHECK(MuLaw(0) == 0xff && MuLaw(1) == 0x80 && MuLaw(-1) == 0x00 && MuLaw(7) == 0x80 && MuLaw(-7) == 0x00); // the ends, as G.711 has them
	CHECK(MuLaw(std::numeric_limits<float>::quiet_NaN()) == 0xff && MuLaw(std::numeric_limits<float>::infinity()) == 0xff);
	bool same = true, up = true;
	float last = -2;
	for (int i = -32000; i <= 32000; i++) {
		const float x = static_cast<float>(i) / 32768, y = FromMuLaw(MuLaw(x));
		same = same && std::abs(x - y) <= std::abs(x) / 30 + 0.0002f;
		up   = up && y >= last;
		last = y;
	}
	CHECK(same && up);
}

struct Sent {
	uint64_t             at_us = 0;
	std::vector<uint8_t> report;
};

// A title that sends a tone to one controller, and that controller.
struct Grip {
	GripStream        stream;
	std::vector<Sent> sent;
	uint64_t          now     = 1000000;
	bool              takes   = true;
	uint64_t          each_us = 0; // so long it takes with one
	double            hz = 160, strength = 0.5;
	double            offset = 0; // that stays as it is, also without a tone

	explicit Grip(GripFormat format): stream(format) {}

	// `plays`: whether pieces come, `loud`: whether there is something in them.
	void Run(uint64_t for_us, bool loud, bool plays = true) {
		const uint64_t end  = now + for_us;
		uint64_t       next = m_piece_at > now ? m_piece_at : now, ask = now;
		while (now < end) {
			if (plays && now >= next) {
				std::vector<uint8_t> piece;
				for (int i = 0; i < PAD_WAVEFORM_FORMAT.frames; i++, m_at++) {
					const auto x = static_cast<int16_t>(std::lround(((loud ? std::sin(2 * std::numbers::pi * hz * m_at / PAD_WAVEFORM_FORMAT.rate) * strength : 0) + offset) * 32767));
					for (const int y: {int {x}, x / 2}) { // the right one half as strong
						piece.push_back(static_cast<uint8_t>(y & 0xff));
						piece.push_back(static_cast<uint8_t>(y >> 8 & 0xff));
					}
				}
				next += 16000000 / 3000;
				if (stream.Put(now, PAD_WAVEFORM_FORMAT, piece)) {
					ask = std::min(ask, now);
				}
			}
			if (now >= ask) {
				Ask(ask);
			}
			now = std::max(now + 1, std::min({end, plays ? next : end, ask}));
		}
		m_piece_at = next;
	}
	void Ask(uint64_t& ask) {
		std::array<uint8_t, GripStream::REPORT> report;
		const size_t                            size = stream.Next(now, report, ask);
		if (size != 0) {
			sent.push_back({now, {report.begin(), report.begin() + static_cast<ptrdiff_t>(size)}});
			now += each_us;
			stream.Wrote(now, takes);
			ask = now;
		}
	}
	[[nodiscard]] bool Plays() const { return stream.Plays(now); }
	[[nodiscard]] bool IsBroken() const { return stream.IsBroken(now); }
	// Until there is nothing more.
	void Empty() {
		for (uint64_t ask = now; ask != GripStream::NEVER;) {
			now = std::max(now, ask);
			Ask(ask);
		}
	}
	[[nodiscard]] size_t Count(uint8_t id, int second = -1) const {
		return static_cast<size_t>(std::ranges::count_if(sent, [&](const Sent& s) { return s.report[0] == id && (second < 0 || s.report[1] == second); }));
	}
	// The greatest value of a grip, and how often the wave turned.
	[[nodiscard]] std::pair<float, int> Felt(size_t side) const {
		float most = 0, last = 0;
		int   turns = 0;
		for (const Sent& s: sent) {
			for (size_t i = 0; s.report[0] == 0x88 && i < 31; i++) {
				const float x = FromMuLaw(s.report[2 + side * 31 + i]);
				most          = std::max(most, std::abs(x));
				turns += last < 0 && x > 0 ? 1 : 0;
				last = x != 0 ? x : last;
			}
		}
		return {most, turns};
	}

private:
	int      m_at       = 0;
	uint64_t m_piece_at = 0;
};

const GripFormat BY_CABLE {8, 8000}, BY_RECEIVER {9, 4000};

void WhoHasGrips() {
	CHECK(GripFormatOf(VALVE, 0x1302, false) == BY_CABLE && GripFormatOf(VALVE, 0x1302, true) == BY_CABLE && GripFormatOf(VALVE, 0x1304, false) == BY_RECEIVER);
	CHECK(GripFormatOf(VALVE, 0x1303, true) == BY_RECEIVER && !GripFormatOf(VALVE, 0x1303, false)); // Bluetooth was measured on Windows alone
	for (const uint16_t other: {0x1102, 0x1142, 0x1205, 0x1305, 0x11ff}) {
		CHECK(!GripFormatOf(VALVE, other, true));
	}
	CHECK(!GripFormatOf(0x054c, 0x1302, true) && IsGripReceiver(VALVE, 0x1304) && !IsGripReceiver(VALVE, 0x1302) && !IsGripReceiver(0x054c, 0x1304));
}

// What a device says of itself, cut down to what matters here: "report id" is 0x85 and the number.
void WhoKnowsTheReports() {
	using Bytes = std::vector<uint8_t>;
	const Bytes both {0x06, 0x00, 0xff, 0x09, 0x01, 0xa1, 0x01, 0x85, 0x80, 0x95, 0x09, 0x91, 0x02, 0x85, 0x86, 0x95, 0x03, 0x91, 0x02, 0x85, 0x88, 0x95, 0x3f, 0x91, 0x02, 0xc0};
	CHECK(KnowsGripReports(both));
	for (const size_t at: {size_t {14}, size_t {20}}) { // without the one or the other
		Bytes one = both;
		one[at]   = 0x81;
		CHECK(!KnowsGripReports(one));
	}
	// A keyboard; values that look like both; one that ends in the middle; nothing.
	CHECK(!KnowsGripReports(Bytes {0x05, 0x01, 0x09, 0x06, 0xa1, 0x01, 0x95, 0x08, 0x81, 0x02, 0xc0}));
	CHECK(!KnowsGripReports(Bytes {0x27, 0x85, 0x86, 0x85, 0x88, 0x26, 0x85, 0x86, 0x26, 0x85, 0x88, 0xfe, 0x04, 0x00, 0x85, 0x86, 0x85, 0x88}));
	CHECK(!KnowsGripReports(std::span(both).first(20)) && !KnowsGripReports({}) && !KnowsGripReports(Bytes {0xfe}) && !KnowsGripReports(Bytes {0x85}));
	// After an item of the long kind they count again.
	CHECK(KnowsGripReports(Bytes {0xfe, 0x01, 0x00, 0x85, 0x85, 0x86, 0x85, 0x88}));
}

void GripsPlay() {
	for (const GripFormat& format: {BY_CABLE, BY_RECEIVER}) {
		Grip g(format);
		g.Run(2000000, false);
		CHECK(g.sent.empty() && !g.Plays()); // nothing to feel: the controller hears nothing of us
		const uint64_t begun = g.now;
		g.Run(1000000, true);
		CHECK(g.Plays() && g.sent.size() > 10);
		// Switched on first, both channels, in the coding of this way to it.
		CHECK((g.sent[0].report == std::vector<uint8_t> {0x86, 2, 5, format.code}) && (g.sent[1].report == std::vector<uint8_t> {0x86, 2, 2, format.code}) && g.sent[2].report[0] == 0x88);
		CHECK(g.sent[0].at_us - begun < 6000);
		// A second of it, at its pace: 258 or 129 reports, never two at once.
		const double due = format.rate / 31.0;
		CHECK(std::abs(static_cast<double>(g.Count(0x88)) - due) < due * 0.03);
		uint64_t closest = UINT64_MAX;
		for (size_t i = 3; i < g.sent.size(); i++) {
			CHECK(g.sent[i].report.size() == 64 && g.sent[i].report[1] == 31);
			closest = std::min(closest, g.sent[i].at_us - g.sent[i - 1].at_us);
		}
		CHECK(closest + 2 >= 31000000 / format.rate);
		// The tone that was sent, 5 dB weaker, and the right one half of the left.
		const auto left = g.Felt(0), right = g.Felt(1);
		CHECK(left.first > 0.25f && left.first < 0.31f && std::abs(right.first - left.first / 2) < 0.02f && std::abs(left.second - 160) <= 4 && std::abs(right.second - 160) <= 4);

		// 100 ms after the end it is switched off, though pieces of silence still come, and then nothing more is sent.
		g.sent.clear();
		const uint64_t over = g.now;
		g.Run(1000000, false);
		CHECK(!g.Plays() && g.Count(0x86, 1) == 2 && g.Count(0x86, 2) == 0 && g.sent.back().report == (std::vector<uint8_t> {0x86, 1, 2, format.code}));
		CHECK(g.sent.back().at_us > over + 90000 && g.sent.back().at_us < over + 140000);
		// The next one begins at once: no silence from before stands in its way.
		g.sent.clear();
		const uint64_t again = g.now;
		g.Run(100000, true);
		uint64_t first = 0;
		for (const Sent& s: g.sent) {
			first = first == 0 && s.report[0] == 0x88 && std::ranges::any_of(std::span(s.report).subspan(2), [](uint8_t c) { return std::abs(FromMuLaw(c)) > 0.05f; }) ? s.at_us : first;
		}
		CHECK(first != 0 && first - again < 25000);
	}
	// As it was measured: 5 dB less than on a DualSense from 40 to 500 Hz, 20 dB less at 800.
	for (const GripFormat& format: {BY_CABLE, BY_RECEIVER}) {
		const auto decibels = [&](double hz) {
			Grip g(format);
			g.hz = hz;
			g.Run(300000, true);
			g.sent.clear(); // (how a tone begins is another matter)
			g.Run(300000, true);
			return 20 * std::log10(static_cast<double>(g.Felt(0).first) / 0.5);
		};
		const double lowest = decibels(40), low = decibels(150), middle = decibels(500), high = decibels(800), highest = decibels(1200);
		std::printf("grips at %u: %.1f dB at 40 Hz, %.1f at 150, %.1f at 500, %.1f at 800, %.1f at 1200\n", format.rate, lowest, low, middle, high, highest);
		CHECK(std::abs(lowest + 5) < 1 && std::abs(low + 5) < 0.5 && std::abs(middle + 5) < 1.5 && std::abs(high + 20) < 1.5 && std::abs(highest + 20) < 1.5);
	}
}

void GripsHoldNothing() {
	// An offset that stays as it is moves nothing: the sound is not switched on for it.
	Grip g(BY_CABLE);
	g.offset = 0.4;
	g.Run(1000000, false);
	CHECK(g.sent.empty() && !g.Plays());
	// Under a tone it is taken out, and it does not keep the sound on when the tone is over.
	g.Run(300000, true);
	g.sent.clear();
	g.Run(300000, true);
	double sum = 0, count = 0;
	for (const Sent& s: g.sent) {
		for (size_t i = 0; s.report[0] == 0x88 && i < 31; i++, count++) {
			sum += static_cast<double>(FromMuLaw(s.report[2 + i]));
		}
	}
	CHECK(count > 1000 && std::abs(sum / count) < 0.01 && g.Felt(0).first < 0.35f);
	g.Run(500000, false);
	CHECK(!g.Plays() && g.Count(0x86, 1) == 2);
}

void GripsKeepOn() {
	// "On" again every three seconds, between two of the others.
	Grip g(BY_RECEIVER);
	g.Run(10000000, true);
	CHECK(g.Count(0x86, 2) == 8 && g.Count(0x86, 1) == 0);
	// The title falls silent, or the pages come: at once nothing is felt, and it is switched off soon.
	g.stream.Silent();
	g.sent.clear();
	g.Run(300000, false, false);
	g.sent.erase(g.sent.begin(), g.sent.begin() + 1); // (the filter's last millisecond)
	CHECK(g.Count(0x88) > 5 && g.Felt(0).first < 0.01f && g.Count(0x86, 1) == 2 && !g.Plays());
	// Pieces that stop coming, as when the connection is lost.
	g.Run(200000, true);
	CHECK(g.Plays());
	g.Run(300000, false, false);
	CHECK(!g.Plays() && g.Count(0x86, 1) == 4);
	// The end in the middle of a sound: off is the last that it hears, and nothing begins any more.
	g.Run(200000, true);
	g.stream.End();
	g.sent.clear();
	g.Empty();
	CHECK(g.sent.size() == 2 && g.Count(0x86, 1) == 2 && !g.Plays());
	g.Run(200000, true);
	CHECK(g.sent.size() == 2);

	// An engine that never stops: one report in 25000 is left out, so that the controller's slower clock gathers no delay. 200 s by the cable are 51600.
	Grip engine(BY_CABLE);
	engine.Run(200000000, true);
	const auto due = static_cast<size_t>(200 * 8000 / 31);
	CHECK(engine.Count(0x88) + 2 <= due + 2 && engine.Count(0x88) + 6 >= due);
	size_t holes = 0;
	uint64_t last = 0;
	for (const Sent& s: engine.sent) {
		holes += s.report[0] == 0x88 && last != 0 && s.at_us - last > 7000 ? 1 : 0;
		last = s.report[0] == 0x88 ? s.at_us : last;
	}
	CHECK(holes == 2);
}

void GripsRefused() {
	// A stall: tried again, switched on anew, and then it goes on.
	Grip g(BY_CABLE);
	g.Run(500000, true);
	g.takes = false;
	g.Run(200000, true);
	const size_t tried = g.sent.size();
	g.takes = true;
	g.sent.clear();
	g.Run(500000, true);
	CHECK(!g.IsBroken() && g.Plays() && g.Count(0x86, 2) >= 2 && g.Count(0x88) > 100 && tried < 200);
	// It never comes back: given up after a second, however long each of them takes, and then nothing more is tried.
	for (const uint64_t each_us: {uint64_t {0}, uint64_t {200000}}) {
		Grip gone(BY_CABLE);
		gone.Run(200000, true);
		gone.takes   = false;
		gone.each_us = each_us;
		gone.sent.clear();
		gone.Run(3000000, true);
		CHECK(gone.IsBroken() && !gone.stream.IsSlow(gone.now) && !gone.Plays() && gone.sent.size() >= 5 && gone.sent.size() < 130);
		CHECK(gone.sent.back().at_us - gone.sent.front().at_us > 700000 && gone.sent.back().at_us - gone.sent.front().at_us < 1300000);
		CHECK(gone.Count(0x86, 1) == 1 && gone.sent.back().report[1] == 1 && gone.stream.IsThereOn()); // the last try is to switch it off
	}
	// Off is refused once: said again.
	Grip off(BY_CABLE);
	off.Run(200000, true);
	off.stream.End();
	off.takes = false;
	uint64_t ask = off.now;
	off.sent.clear();
	off.Ask(ask);
	off.takes = true;
	off.Empty();
	CHECK(off.Count(0x86, 1) == 3 && !off.Plays());
	// One that does not come back: after a quarter of a second it does not play any more, though nobody has said how that went. And it stays so when it comes back after all.
	Grip stuck(BY_CABLE);
	stuck.Run(200000, true);
	std::array<uint8_t, GripStream::REPORT> report;
	for (ask = stuck.now; stuck.stream.Next(stuck.now, report, ask) == 0;) {
		stuck.now = ask;
	}
	const uint64_t given = stuck.now;
	stuck.now            = given + GripStream::SLOW_US;
	CHECK(stuck.Plays() && !stuck.IsBroken());
	stuck.now++;
	CHECK(!stuck.Plays() && stuck.IsBroken() && stuck.stream.IsSlow(stuck.now));
	stuck.stream.Wrote(given + 900000, true);
	stuck.now = given + 900001;
	CHECK(!stuck.Plays() && stuck.stream.IsSlow(stuck.now) && stuck.stream.IsThereOn());
	// It is only switched off, for it may take that all the same.
	stuck.sent.clear();
	stuck.Empty();
	CHECK(stuck.sent.size() == 2 && stuck.Count(0x86, 1) == 2 && !stuck.stream.IsThereOn());
	// One that takes longer than it may: it is behind, but never hurries after it.
	Grip slow(BY_RECEIVER);
	slow.each_us = 12000;
	slow.Run(2000000, true);
	slow.each_us = 0;
	slow.sent.clear();
	slow.Run(1000000, true);
	CHECK(slow.Count(0x88) <= 134);
	// What makes no sense changes nothing.
	Grip odd(BY_CABLE);
	CHECK(!odd.stream.Put(1, {.rate = 0, .frames = 4}, std::vector<uint8_t>(1, 1)) && !odd.stream.Put(1, PAD_WAVEFORM_FORMAT, {}));
}

// Controllers that the system lists and does not let this user open: made-up folders in place of /sys/class/hidraw and /dev.
void Rights() {
#if defined(__linux__) && !defined(__ANDROID__)
	if (geteuid() == 0) {
		std::printf("rights: not looked at, root may open everything\n");
		return;
	}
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
	add("hidraw0", of("0003:0000054C:00000CE6"), false);
	add("hidraw1", of("0003:000028DE:00001100"), false); // Valve's too, and no controller
	add("hidraw2", "nothing", false);
	add("hidraw8", of("0003:000028DE"), false); // lines that are not as the kernel writes them
	add("hidraw9", of("0003:000028DE:00001304:1"), false);
	add("hidraw10", of("0003:000028DE:"), false);
	add("hidraw11", of(":000028DE:00001304"), false);
	add("hidraw12", "HID_ID=", false);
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

	// Two controllers on one receiver, and one on another: the system's own tree, with links from its list.
	const auto on = [&](const std::string& name, const char* usb, const char* interface) {
		const fs::path hid = root / "devices" / usb / (std::string(usb) + ":1." + interface) / ("0003:28DE:1304." + name);
		fs::create_directories(hid / "hidraw" / name);
		fs::create_directory_symlink("../..", hid / "hidraw" / name / "device");
		fs::create_directory_symlink(hid / "hidraw" / name, listed / name);
		return SteamReceiverOf("/dev/" + name, listed);
	};
	const std::string first = on("hidraw20", "3-2", "3"), second = on("hidraw21", "3-2", "5"), other = on("hidraw22", "3-4", "3");
	CHECK(first.ends_with("3-2") && first == second && other.ends_with("3-4"));
	CHECK(SteamReceiverOf("/dev/hidraw99", listed).empty() && SteamReceiverOf("", listed).empty());
	fs::remove_all(root);
#else
	CHECK(!MayNotOpenSteamPad()); // no other system has such rights
#endif
}

// A Deck's motion sensor, which is Steam's too: what is done about it, and when.
void MotionIsOff() {
	using Need = MotionWatch::Need;
	MotionWatch watch;
	bool        on    = false; // the sensor
	bool        works = true;  // what we write does something
	uint64_t    now   = 1000000;
	const auto  run   = [&](Need need, uint32_t ms, bool can = true) { // a report every 4 ms, and what was written meanwhile
		std::string written;
		for (uint32_t i = 0; i < ms; i += 4, now += 4000) {
			watch.Heard(on ? std::array {0.0f, 9.8f, 0.0f} : std::array<float, 3> {});
			if (const auto wish = watch.Next(now, can, need); wish != MotionWatch::Wish::Nothing) {
				on = works ? wish == MotionWatch::Wish::On : on;
				written += wish == MotionWatch::Wish::On ? '+' : '-';
			}
		}
		return written;
	};
	CHECK(run(Need::None, 2000).empty() && run(Need::Later, 2000).empty() && !watch.Moves());
	CHECK(run(Need::Now, 60000) == "+" && watch.Moves() && watch.WasSwitchedOn() && !watch.IsSilent()); // while it is on nothing is written
	on = false; // Steam closes its menu
	CHECK(run(Need::Now, 2000) == "+");
	CHECK(run(Need::Later, 2000).empty() && on); // it is open, and has the sensor for itself
	on = false;
	CHECK(run(Need::Later, 2000).empty() && !watch.WasSwitchedOn());
	on = true; // it is open again, and the title ends meanwhile: that was not us
	CHECK(run(Need::Later, 100).empty() && run(Need::None, 2000).empty() && on);
	on = false;
	CHECK(run(Need::Now, 1000) == "+" && run(Need::None, 1000) == "-" && !on); // as it was

	works = false; // four times, and then every five seconds
	CHECK(run(Need::Now, 2000) == "++++" && !watch.IsSilent());
	CHECK(run(Need::Now, 11000) == "+++" && watch.IsSilent() && !watch.Moves());
	on = true;
	CHECK(run(Need::Now, 1000).empty() && !watch.IsSilent());

	watch = {}; // one that cannot be switched
	on    = false;
	CHECK(run(Need::Now, 1800, false).empty() && !watch.IsSilent() && run(Need::Now, 600, false).empty() && watch.IsSilent());
	watch.Restart();
	CHECK(watch.IsSilent()); // that is still known

	CHECK(HasMotionSwitch(VALVE, 0x1205) && !HasMotionSwitch(VALVE, 0x1302) && !HasMotionSwitch(0x054c, 0x1205));
	const auto report = MotionReport(true);
	CHECK(report[0] == 0 && report[1] == 0x87 && report[2] == 3 && report[3] == 0x30 && report[4] == 0x18 && report[5] == 0);
	CHECK(std::all_of(report.begin() + 6, report.end(), [](uint8_t b) { return b == 0; }) && MotionReport(false)[4] == 0);
}

// What gamescope makes of a finger, and what a mouse does.
void FingerOrMouse() {
	using Is = FingerMouse::Is;
	constexpr uint64_t MS = 1000;
	FingerMouse mouse;
	uint64_t    now   = 5000 * MS;
	const auto  moved = [&](float x, float y, bool held = false) { return mouse.Moved(x, y, held, now); };
	const auto  left  = [&](bool down, float x, float y) { return mouse.Button(true, down, x, y, now); };
	const auto  tap   = [&](float x, float y) { // it jumps and is down at once
		now += 700 * MS;
		CHECK(moved(x, y) == Is::Mouse);
		const bool finger = left(true, x, y) == Is::Begins;
		now += 80 * MS;
		CHECK(left(false, x, y) == (finger ? Is::Ends : Is::Mouse));
		return finger;
	};
	CHECK(!tap(0.5f, 0.5f)); // not where nobody makes a mouse of fingers
	mouse.Begin(true);
	CHECK(tap(0.5f, 0.5f) && tap(0.2f, 0.8f) && tap(0.205f, 0.8f)); // the last: near the one before
	now += 300 * MS;
	CHECK(left(true, 0.205f, 0.8f) == Is::Begins && left(false, 0.205f, 0.8f) == Is::Ends); // at the very same place nothing moves
	now += 300 * MS; // a swipe
	CHECK(moved(0.5f, 0.5f) == Is::Mouse && left(true, 0.5f, 0.5f) == Is::Begins);
	for (float x = 0.5f; x < 0.9f; x += 0.1f, now += 8 * MS) {
		CHECK(moved(x, 0.4f, true) == Is::Moves);
	}
	CHECK(left(false, 0.9f, 0.4f) == Is::Ends);
	now += 300 * MS;
	CHECK(moved(0.1f, 0.1f) == Is::Mouse); // the loop fetches the button one frame later
	now += 17 * MS;
	CHECK(left(true, 0.1f, 0.1f) == Is::Begins && moved(0.3f, 0.1f, false) == Is::Gone); // and never sees it end
	CHECK(left(false, 0.3f, 0.1f) == Is::Mouse);

	// A mouse, also after a finger: it is on its way there.
	for (float x = 0.1f; x < 0.5f; x += 0.05f, now += 8 * MS) {
		CHECK(moved(x, 0.3f) == Is::Mouse);
	}
	CHECK(left(true, 0.5f, 0.3f) == Is::Mouse && moved(0.6f, 0.3f, true) == Is::Mouse && left(false, 0.6f, 0.3f) == Is::Mouse);
	now += 2000 * MS; // it rests, and is pressed
	CHECK(left(true, 0.6f, 0.3f) == Is::Mouse && left(false, 0.6f, 0.3f) == Is::Mouse);
	now += 2000 * MS; // the hand shakes as it does
	CHECK(moved(0.602f, 0.3f) == Is::Mouse && left(true, 0.602f, 0.3f) == Is::Mouse && left(false, 0.602f, 0.3f) == Is::Mouse);
	now += 2000 * MS; // one quick step, and pressed when it is there
	CHECK(moved(0.8f, 0.3f) == Is::Mouse);
	now += 200 * MS;
	CHECK(left(true, 0.8f, 0.3f) == Is::Mouse && left(false, 0.8f, 0.3f) == Is::Mouse);
	now += 2000 * MS;
	CHECK(moved(0.2f, 0.3f) == Is::Mouse && mouse.Button(false, true, 0.2f, 0.3f, now) == Is::Mouse); // no finger has a right button
	CHECK(tap(0.7f, 0.7f)); // and a finger after a mouse
}

// The title's picture is the touch pad.
void ScreenIsTouchPad() {
	using Phase = ScreenFingers::Phase;
	constexpr uint64_t MS = 1000;
	const ScreenFingers::Picture WIDE {0, 0.05f, 1, 0.9f}; // 16:9 on 16:10
	PadForTitle   pad;
	ScreenFingers fingers;
	uint64_t      now   = 1000 * MS;
	const auto    take  = [&](Phase phase, uint32_t id, float x, float y) { fingers.Take(phase, id, x, y, WIDE, now, pad); };
	const auto    touch = [&](size_t i) { return pad.State().touches[i]; };
	const auto    held  = [&] { return pad.State().IsHeld(PadButton::Touchpad); };
	const auto    count = [&] { return pad.State().presses[static_cast<size_t>(PadButton::Touchpad)]; };
	take(Phase::Down, 1, 0.5f, 0.5f);
	CHECK(!touch(0).down && !fingers.IsUsed()); // the title does not have the pad
	pad.ToTitle(true);
	take(Phase::Moves, 1, 0.6f, 0.5f);
	CHECK(!touch(0).down); // nor this finger, which was down before

	take(Phase::Down, 1, 0.25f, 0.275f); // a tap: a touch at once, and the press when it goes up
	CHECK(touch(0).down && touch(0).x == 16384 && touch(0).y == 16384 && !held());
	now += 90 * MS;
	take(Phase::Moves, 1, 0.255f, 0.275f);
	take(Phase::Up, 1, 0.255f, 0.275f);
	CHECK(held() && touch(0).down && count() == 1);
	now += 99 * MS;
	fingers.Tick(now, pad);
	CHECK(held() && touch(0).down);
	now += MS;
	fingers.Tick(now, pad);
	CHECK(!held() && !touch(0).down && touch(0).count == 1 && !fingers.IsUsed());

	take(Phase::Down, 1, 0.2f, 0.5f); // a swipe, out of the picture
	take(Phase::Moves, 1, 0.8f, 0.5f);
	CHECK(touch(0).x == 52428 && touch(0).y == 32768);
	take(Phase::Moves, 1, 0.8f, 0.99f);
	CHECK(touch(0).down && touch(0).y == 65535);
	take(Phase::Moves, 1, 0.2f, 0.5f); // and back to where it began
	take(Phase::Up, 1, 0.2f, 0.5f);
	CHECK(!touch(0).down && !held() && count() == 1 && touch(0).count == 2);
	const auto wait = [&](uint64_t ms) {
		now += ms * MS;
		fingers.Tick(now, pad);
	};
	take(Phase::Down, 1, 0.5f, 0.5f); // one that begins to move just in time, and then rests
	wait(499);
	take(Phase::Moves, 1, 0.53f, 0.5f);
	wait(5000);
	take(Phase::Up, 1, 0.53f, 0.5f);
	CHECK(!touch(0).down && !held() && count() == 1);
	take(Phase::Down, 1, 0.5f, 0.5f); // two, and only one of them moves
	take(Phase::Down, 2, 0.8f, 0.5f);
	take(Phase::Moves, 2, 0.6f, 0.5f);
	wait(1000);
	take(Phase::Up, 2, 0.6f, 0.5f);
	wait(1000);
	take(Phase::Up, 1, 0.5f, 0.5f);
	CHECK(!touch(0).down && !touch(1).down && !held() && count() == 1);
	take(Phase::Down, 1, 0.5f, 0.5f); // one that the system takes away
	take(Phase::Gone, 1, 0.5f, 0.5f);
	CHECK(!touch(0).down && !held() && count() == 1);
	take(Phase::Down, 1, 0.5f, 0.02f); // one on the bar, that goes on to the picture
	take(Phase::Moves, 1, 0.5f, 0.5f);
	CHECK(!touch(0).down);

	take(Phase::Down, 1, 0.1f, 0.5f); // two taps, faster than the press lasts
	take(Phase::Up, 1, 0.1f, 0.5f);
	now += 40 * MS;
	take(Phase::Down, 1, 0.1f, 0.5f);
	CHECK(!held() && touch(0).down);
	take(Phase::Up, 1, 0.1f, 0.5f);
	CHECK(held() && count() == 3);
	now += 100 * MS;
	fingers.Tick(now, pad);

	take(Phase::Down, 7, 0.1f, 0.5f); // two fingers, and a third
	take(Phase::Down, 8, 0.9f, 0.5f);
	take(Phase::Down, 9, 0.5f, 0.5f);
	CHECK(touch(0).down && touch(0).x == 6554 && touch(1).down && touch(1).x == 58982);
	take(Phase::Moves, 9, 0.7f, 0.5f);
	take(Phase::Moves, 8, 0.7f, 0.5f);
	CHECK(touch(0).x == 6554 && touch(1).x == 45875);
	pad.ToTitle(false); // the panel opens
	CHECK(!touch(0).down && !touch(1).down);
	fingers.LetGo(pad);
	pad.ToTitle(true);
	take(Phase::Moves, 8, 0.6f, 0.5f);
	take(Phase::Up, 7, 0.1f, 0.5f);
	CHECK(!touch(0).down && !touch(1).down && !held() && !fingers.IsUsed());

	const auto before = count(); // one that stays presses, for as long as it is down
	take(Phase::Down, 1, 0.5f, 0.5f);
	take(Phase::Moves, 1, 0.51f, 0.5f); // (no hand is quite still)
	wait(499);
	CHECK(!held());
	wait(1);
	CHECK(held() && touch(0).down);
	take(Phase::Moves, 1, 0.8f, 0.5f);
	wait(10000);
	CHECK(held() && touch(0).x == 52428);
	take(Phase::Down, 2, 0.2f, 0.5f); // another one beside it changes nothing
	take(Phase::Moves, 2, 0.4f, 0.5f);
	take(Phase::Up, 2, 0.4f, 0.5f);
	CHECK(held() && touch(0).down);
	take(Phase::Up, 1, 0.8f, 0.5f);
	CHECK(!held() && !touch(0).down && count() == static_cast<uint8_t>(before + 1) && !fingers.IsUsed());
	take(Phase::Down, 1, 0.5f, 0.5f);
	wait(500);
	CHECK(held());
	pad.ToTitle(false); // the panel opens on it
	fingers.LetGo(pad);
	CHECK(!held());
	pad.ToTitle(true);
	wait(1000);
	CHECK(!held() && !touch(0).down);

	// Beside the pad's own: whoever came first has the place.
	pad.Touch(0, true, 1000, 1000);
	take(Phase::Down, 1, 0.5f, 0.5f);
	CHECK(touch(0).x == 1000 && touch(1).down && touch(1).x == 32768);
	pad.Touch(1, true, 60000, 60000);
	CHECK(touch(1).x == 32768);
	take(Phase::Up, 1, 0.5f, 0.5f);
	pad.Button(PadButton::Touchpad, true); // both press it
	now += 100 * MS;
	fingers.Tick(now, pad);
	CHECK(held() && !touch(1).down);
	pad.Button(PadButton::Touchpad, false);
	pad.Touch(1, true, 60000, 50000); // it has been down all the time
	CHECK(!held() && !touch(1).down);
	pad.Touch(1, false, 0, 0);
	pad.Touch(1, true, 60000, 60000);
	take(Phase::Down, 1, 0.5f, 0.5f); // both are taken
	CHECK(touch(0).x == 1000 && touch(1).x == 60000 && !fingers.IsUsed());

	fingers.Take(Phase::Down, 1, 0.5f, 0.5f, {}, now, pad); // no picture
	CHECK(!fingers.IsUsed());
}

// A device in somebody's hands, and what its sensors say of it: x to the right, y out of the screen, z from the screen's upper edge to the lower one; in the room y is up, and the player looks along -z.
struct MadeUpDeck {
	using Vector = std::array<double, 3>;

	std::array<Vector, 3> axes {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}}; // the device's own, in the room
	Vector                rate      = {};                          // around its own
	Vector                moved     = {};                          // by the hand, besides gravity, along its own
	uint32_t              at_us     = 0xfff00000;                  // the sensor's clock wraps around soon

	explicit MadeUpDeck(double hold_degrees) { Turn({hold_degrees * std::numbers::pi / 180, 0, 0}); }

	static Vector Cross(const Vector& a, const Vector& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
	static double Dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
	// By an angle around its own axes.
	void Turn(const Vector& by) {
		const double angle = std::sqrt(Dot(by, by));
		if (angle == 0) {
			return;
		}
		Vector around = {};
		for (size_t i = 0; i < 3; i++) {
			for (size_t k = 0; k < 3; k++) {
				around[k] += by[i] / angle * axes[i][k];
			}
		}
		for (Vector& a: axes) {
			const Vector side  = Cross(around, a);
			const double along = Dot(around, a);
			for (size_t k = 0; k < 3; k++) {
				a[k] = a[k] * std::cos(angle) + side[k] * std::sin(angle) + around[k] * along * (1 - std::cos(angle));
			}
		}
	}
	// Turning in the room to the left, as whoever turns with the chair does it.
	static Vector ToTheLeft(const MadeUpDeck& deck, double rate) { return {rate * deck.axes[0][1], rate * deck.axes[1][1], rate * deck.axes[2][1]}; }

	[[nodiscard]] std::array<float, 3> Gyro() const { return {static_cast<float>(rate[0]), static_cast<float>(rate[1]), static_cast<float>(rate[2])}; }
	[[nodiscard]] std::array<float, 3> Acceleration() const {
		std::array<float, 3> a = {};
		for (size_t i = 0; i < 3; i++) {
			a[i] = static_cast<float>(axes[i][1] * 9.80665 + moved[i]);
		}
		return a;
	}
	// So many seconds of samples, one each 4 ms.
	void Tell(WhereUpIs& to, double seconds) {
		for (int i = 0; i < static_cast<int>(std::lround(seconds * 250)); i++) {
			at_us += 4000;
			Turn({rate[0] * 0.004, rate[1] * 0.004, rate[2] * 0.004});
			to.Turns(at_us, Gyro());
			to.Accelerates(at_us, Acceleration());
		}
	}
	[[nodiscard]] SensorValues Up() const { return {static_cast<float>(axes[0][1]), static_cast<float>(axes[1][1]), static_cast<float>(axes[2][1])}; }
};

bool Alike(const SensorValues& a, const SensorValues& b, float most = 0.0001f) {
	return std::abs(a[0] - b[0]) <= most && std::abs(a[1] - b[1]) <= most && std::abs(a[2] - b[2]) <= most;
}

// Yaw. What a title has of it: x up and down, y to the left and right, z tilted like a steering wheel; each positive as a controller that lies flat says it.
void DeckAsController() {
	constexpr float G = 9.80665f, HALF = 0.70710678f;
	struct How {
		double       hold;
		SensorValues down;         // of the acceleration at rest
		SensorValues in_the_room;  // of a turn to the left in the room by 1 rad/s
	};
	// Upright; leaned back by 45 degrees; flat; on the back with the screen above, where nobody can turn it in the room but like a steering wheel.
	for (const How& how: {How {90, {0, G, 0}, {0, 1, 0}}, How {45, {0, G * HALF, G * HALF}, {0, HALF, HALF}}, How {0, {0, 0, G}, {0, 0, 1}}, How {180, {0, 0, -G}, {0, 0, -1}}}) {
		MadeUpDeck deck(how.hold);
		CHECK(Alike(QuarterTurn(deck.Acceleration()), how.down));
		deck.rate = MadeUpDeck::ToTheLeft(deck, 1);
		CHECK(Alike(QuarterTurn(deck.Gyro()), how.in_the_room));
	}
	// Its own axes, however it is held: the lower edge towards the player is up; the right grip away from the player is left; tilted against the clock.
	CHECK(QuarterTurn({1, 0, 0}) == (SensorValues {1, 0, 0}) && QuarterTurn({0, 0, -1}) == (SensorValues {0, 1, 0}) && QuarterTurn({0, 1, 0}) == (SensorValues {0, 0, 1}));
	// Nothing but a rotation, whatever comes: lengths, angles between two, and right stays right (a mirror would turn the third around).
	std::minstd_rand random(7);
	const auto       any = [&] {
		SensorValues v {};
		for (float& part: v) {
			part = (static_cast<float>(random() % 20001) - 10000) / 250; // up to 40
		}
		return v;
	};
	const auto dot   = [](const SensorValues& a, const SensorValues& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
	const auto cross = [](const SensorValues& a, const SensorValues& b) { return SensorValues {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
	for (int i = 0; i < 10000; i++) {
		const SensorValues a = any(), b = any();
		CHECK(std::abs(dot(QuarterTurn(a), QuarterTurn(b)) - dot(a, b)) < 0.01f && Alike(QuarterTurn(cross(a, b)), cross(QuarterTurn(a), QuarterTurn(b)), 0.01f));
	}
}

// Player space: a turn in the room is all there, however the device leans.
void TurnedByGravity() {
	for (const double hold: {0.0, 20.0, 45.0, 60.0, 90.0, 120.0, 180.0}) {
		for (const double rate: {1.5, -1.5}) {
			MadeUpDeck deck(hold);
			deck.rate = MadeUpDeck::ToTheLeft(deck, rate);
			CHECK(std::abs(PlayerTurning(deck.Gyro(), deck.Up()) - rate) < 0.001);
		}
	}
	// Up to 45 degrees off it is still all of it, and with the sign of the room; at a right angle none.
	const SensorValues up = MadeUpDeck(90).Up();
	const auto         off = [&](double degrees) { return PlayerTurning({0, static_cast<float>(2 * std::sin(degrees * std::numbers::pi / 180)), static_cast<float>(-2 * std::cos(degrees * std::numbers::pi / 180))}, up); };
	CHECK(std::abs(off(0) - 2) < 0.001f && std::abs(off(44) - 2) < 0.001f && std::abs(off(-44) - 2) < 0.001f && std::abs(off(60) - 1.41f) < 0.001f && std::abs(off(90)) < 0.001f && std::abs(off(180) + 2) < 0.001f);
	// Up and down is none of it, and never more comes out than the hands turned.
	CHECK(PlayerTurning({3, 0, 0}, up) == 0 && PlayerTurning({3, 0, 0}, MadeUpDeck(45).Up()) == 0);
	std::minstd_rand random(3);
	for (int i = 0; i < 10000; i++) {
		MadeUpDeck deck(static_cast<double>(random() % 360));
		deck.Turn({0, static_cast<double>(random() % 628) / 100, 0});
		const auto value = [&] { return (static_cast<float>(random() % 2001) - 1000) / 100; };
		const SensorValues gyro {value(), value(), value()};
		CHECK(std::abs(PlayerTurning(gyro, deck.Up())) <= std::hypot(gyro[1], gyro[2]) + 0.0001f);
	}
	// On its side gravity says nothing of left and right.
	MadeUpDeck side(90);
	side.Turn({0, std::numbers::pi / 2, 0});
	CHECK(std::abs(PlayerTurning({0, 2, 2}, side.Up())) < 0.001f);
}

void WhichWayIsUp() {
	const double degree = std::numbers::pi / 180;
	MadeUpDeck   deck(60);
	WhereUpIs    up;
	CHECK(!up.Up() && !HeldDegrees(up.Up()));
	deck.Tell(up, 0.08);
	CHECK(!up.Up()); // just begun
	deck.Tell(up, 0.04);
	CHECK(up.Up() && Alike(*up.Up(), deck.Up(), 0.001f) && HeldDegrees(up.Up()) == 60);
	// Quickly about, for three seconds, with a hand that trembles: within two degrees all the time.
	std::minstd_rand random;
	const auto       tremble = [&](double most) { return most * (static_cast<double>(random() % 2001) - 1000) / 1000; };
	float            worst   = 0;
	for (int i = 0; i < 750; i++) {
		deck.rate  = {4 * std::cos(i * 0.03), 3 * std::sin(i * 0.02), 2 * std::cos(i * 0.05)};
		deck.moved = {tremble(1.5), tremble(1.5), tremble(1.5)};
		deck.Tell(up, 0.004);
		const auto is = deck.Up();
		CHECK(up.Up().has_value());
		if (up.Up()) {
			worst = std::max(worst, std::acos(std::min((*up.Up())[0] * is[0] + (*up.Up())[1] * is[1] + (*up.Up())[2] * is[2], 1.0f)));
		}
	}
	std::printf("  up, while it is turned about and trembles: %.2f degrees off at most\n", worst / degree);
	CHECK(worst < 2 * degree);
	// A gyro that says something at rest is held by gravity.
	MadeUpDeck still(45);
	WhereUpIs  drifts;
	for (int i = 0; i < 2500; i++) {
		still.at_us += 4000;
		drifts.Turns(still.at_us, {0.02f, 0, 0});
		drifts.Accelerates(still.at_us, still.Acceleration());
	}
	CHECK(drifts.Up() && Alike(*drifts.Up(), still.Up(), 0.025f));
	// Shaken: a moment is nothing, long is not sure any more, and soon after it is again.
	still.moved = {25, 0, 0};
	still.Tell(drifts, 0.4);
	CHECK(drifts.Up().has_value());
	still.Tell(drifts, 0.2);
	CHECK(!drifts.Up());
	still.moved = {};
	still.Tell(drifts, 0.004);
	CHECK(!drifts.Up());
	still.Tell(drifts, 0.2);
	CHECK(drifts.Up() && HeldDegrees(drifts.Up()) == 45);
	// It was off for a while and is held otherwise now.
	MadeUpDeck other(10);
	other.at_us = still.at_us + 3000000;
	other.Tell(drifts, 0.004);
	CHECK(!drifts.Up());
	other.Tell(drifts, 0.2);
	CHECK(HeldDegrees(drifts.Up()) == 10);
	// A sensor that says nothing, or nonsense.
	for (const float value: {0.0f, std::numeric_limits<float>::quiet_NaN()}) {
		WhereUpIs none;
		for (uint32_t at = 4000; at < 1000000; at += 4000) {
			none.Turns(at, {value, 0, 0});
			none.Accelerates(at, {0, value, 0});
		}
		CHECK(!none.Up());
	}
	// What the report says.
	CHECK(HeldDegrees(MadeUpDeck(0).Up()) == 0 && HeldDegrees(MadeUpDeck(90).Up()) == 90 && HeldDegrees(MadeUpDeck(150).Up()) == 150 && HeldDegrees(MadeUpDeck(-30).Up()) == -30);
	MadeUpDeck side(90);
	side.Turn({0, std::numbers::pi / 2, 0});
	CHECK(!HeldDegrees(side.Up()));
}

} // namespace

int main() {
	NoErrorWindows();
	WhatTheTitleSees();
	Chord();
	MotionIsOff();
	FingerOrMouse();
	ScreenIsTouchPad();
	Numbers();
	Which();
	Turning();
	DualSenseReports();
	Devices();
	Keyboard();
	Batteries();
	Rights();
	Pieces();
	MuLawCodes();
	WhoHasGrips();
	WhoKnowsTheReports();
	GripsPlay();
	GripsHoldNothing();
	GripsKeepOn();
	GripsRefused();
	DeckAsController();
	TurnedByGravity();
	WhichWayIsUp();
	return Result();
}
