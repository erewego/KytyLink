// The headset's face with a headset that is not there (made-up-headset.h): what each eye sees, what the controllers do, and all that goes wrong with such
// things. Then the whole app in it, hidden, against a host in the same program.
//
// "headset_tests pictures FOLDER [plain]" writes what the left eye sees, to be looked at: with controllers of the test's own making (made-up-model.h), or with the app's plain ones. "headset_tests against ADDRESS SECRETFILE FOLDER" plays with a host in another
// program (made_up_host) and writes that. "headset_tests sharp FOLDER" writes small letters as each of the filters shows them, at the sizes of a real headset. "headset_tests runtime" is short: what the report says of
// the headset's software. So is "headset_tests pages": the app's pages in there. "headset_tests storm SECONDS" is longer with what goes wrong at any time. Without a graphics card that can code and show it is skipped (77).
#include "app/headset/controllerPad.h"
#include "app/headset/eyeSize.h"
#include "app/headset/gripNotes.h"
#include "app/headset/handControls.h"
#include "app/headset/handDrive.h"
#include "app/headset/handPlaces.h"
#include "app/headset/trackpad.h"
#include "app/headset/headsetFacts.h"
#include "app/headset/headsetScreen.h"
#include "app/headset/mayBeThere.h"
#include "app/headset/roomPipes.h"
#include "app/headset/speedCheck.h"
#include "app/headset/trueRate.h"
#include "app/report/reportFile.h"
#include "app/ui/pages.h"
#include "app/ui/sizes.h"
#include "app/window/settingsFile.h"
#include "app/window/appWindow.h"
#include "app/window/steamVrMenu.h"
#include "session/announcer.h"
#include "session/hostPairing.h"
#include "session/hostSession.h"
#include "transport/sleeper.h"

#include "by-fragment.h"
#include "made-up-headset.h"
#include "made-up-parts.h"
#include "made-up-title.h"
#include "made-up-video.h"
#include "openxr-places.h"
#include "own-name.h"
#include "pads-check.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <random>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <vector>

using namespace KytyLink;

namespace {

const std::string  SECRET_FILE = OwnName("headset-tests.secret");
constexpr uint64_t SECOND_US   = 1000000;
constexpr size_t   MUCH        = size_t {32} << 20u;

using Seen = MadeUpHeadset::Seen;

bool Near(float a, float b, float off = 1e-3f) {
	return std::abs(a - b) <= off;
}
bool Near(const Vector3& a, const Vector3& b, float off = 1e-3f) {
	return Near(a[0], b[0], off) && Near(a[1], b[1], off) && Near(a[2], b[2], off);
}

// ---- Without a headset

void Places() {
	const Pose left = Upright(1.5707963f, {1, 2, 3}); // a quarter to the left
	CHECK(Near(Turned(left.orientation, {0, 0, -1}), {-1, 0, 0}) && Near(Heading(left.orientation), 1.5707963f));
	const Pose joined = Joined(left, {{0, 0, 0, 1}, {0, 0, -2}});
	CHECK(Near(joined.position, {-1, 2, 3}));
	const Pose back = Joined(Inverse(left), joined);
	CHECK(Near(back.position, {0, 0, -2}) && Near(std::abs(back.orientation[3]), 1));
	CHECK(Heading({0.7071068f, 0, 0, 0.7071068f}) == 0); // straight up
	// A ray from each side, also one that points at the eye: it ends where it has to, and is seen from its front.
	const Vector3 eye = {0, 0, 0};
	for (const Vector3& to: {Vector3 {0, 0, -2}, Vector3 {1, 1, -2}, Vector3 {-2, 0.5f, 0.1f}, Vector3 {0, -1, 0}, Vector3 {0.2f, 0, 2}}) {
		for (const Vector3& from: {Vector3 {0.2f, -0.3f, -0.3f}, Vector3 {-0.3f, -0.2f, 0.4f}, Vector3 {0, 0, -1}}) {
			float      length = 0;
			const Pose at     = Along(from, to, eye, length);
			CHECK(length > 0 && Near(Joined(at, {{0, 0, 0, 1}, {0, length / 2, 0}}).position, to) && Near(Joined(at, {{0, 0, 0, 1}, {0, -length / 2, 0}}).position, from));
			const Vector3 front = Turned(at.orientation, {0, 0, 1});
			CHECK(IsRight(at) && front[0] * -at.position[0] + front[1] * -at.position[1] + front[2] * -at.position[2] >= -1e-3f);
		}
	}
	float length = 1;
	Along(eye, eye, eye, length);
	CHECK(length == 0);
}

// What was found by feeling must not change by accident.
void Drives() {
	HandDrive tick; // 12 ms at full strength: one push of 25
	auto      turn = tick.Next(1, SECOND_US);
	CHECK(Near(turn.strength, 0.8f) && turn.us == 25000);
	turn = tick.Next(0, SECOND_US + 11000);
	CHECK(Near(turn.strength, 0.8f) && turn.us == 14000);
	CHECK(tick.Next(0, SECOND_US + 26000).strength == 0);
	CHECK(tick.Next(1, SECOND_US + 50000).strength == 0); // too soon after it
	HandDrive long_knock;
	long_knock.Next(0.5f, SECOND_US);
	CHECK(Near(long_knock.Next(0.5f, SECOND_US + 30000).strength, 0.65f) && long_knock.Next(0.5f, SECOND_US + 46000).strength == 0);
	HandDrive engine; // what goes on
	float     strength = 0;
	for (uint64_t at = SECOND_US; at < 3 * SECOND_US; at += 11000) {
		strength = engine.Next(0.4f, at).strength;
	}
	CHECK(strength > 0.26f && strength < 0.28f);
	CHECK(engine.Next(0, 3 * SECOND_US).strength == 0);
}

// The tables against the lists of the specification: nothing in them is made up, no kind needs an extension that is not asked for, and what a kind has and nobody takes is known.
void Tables() {
	// The system's own; what another place of the same part tells as well; and sensors for what no title can be told.
	const std::set<std::string> left_out = {"input/system/click", "input/system/touch", "input/trigger/click"};
	const std::set<std::string> no_taker = {"input/thumb_meta/proximity_meta", "input/trigger/proximity_meta", "input/trigger/curl_meta", "input/trigger/slide_meta", "input/trigger/force",
	                                        "input/grip_surface/pose"};
	for (const auto& kind: HAND_PROFILES) {
		const auto at = std::ranges::find_if(OpenXrKinds(), [&](const OpenXrKind& k) { return std::string(k.profile) == kind.name; });
		CHECK(at != OpenXrKinds().end());
		if (at == OpenXrKinds().end()) {
			continue;
		}
		CHECK((kind.extension == nullptr) == (at->extension == nullptr) && (kind.extension == nullptr || std::string(kind.extension) == at->extension));
		for (size_t hand = 0; hand < 2; hand++) {
			auto                  has = at->Of(hand);
			std::set<std::string> taken;
			for (const auto& place: kind.places) {
				if (place.at[hand] != nullptr) {
					if (!has.contains(place.at[hand])) {
						std::printf("%s: %s is in no list of the specification\n", kind.name, place.at[hand]);
						CHECK(false);
					}
					taken.insert(place.at[hand]);
				}
			}
			for (const auto& place: has) {
				const auto parent = place.substr(0, place.rfind('/'));
				const bool axis   = (place.ends_with("/x") || place.ends_with("/y")) && taken.contains(parent);
				const bool twice  = place == "input/squeeze/click" && taken.contains("input/squeeze/value"); // the switch at its end
				if (!taken.contains(place) && !axis && !twice && !left_out.contains(place) && !no_taker.contains(place)) {
					std::printf("%s: %s is not used\n", kind.name, place.c_str());
					CHECK(false);
				}
			}
		}
	}
}

// Where a press falls on a trackpad, and what the stick does meanwhile. `at_ms` is when.
void Trackpads() {
	const auto button = [](const TrackpadRule& rule, size_t hand, float x, float y) { return Trackpad().Take(rule, hand, {.on = true, .x = x, .y = y, .press = 1}, 0).button; };
	const auto ms     = [](int64_t at) { return at * 1000000; };
	const TrackpadRule& wand  = *KindOf("/interaction_profiles/htc/vive_controller", "").trackpad;
	const TrackpadRule& mixed = *KindOf("/interaction_profiles/microsoft/motion_controller", "").trackpad;
	const TrackpadRule& index = *KindOf("/interaction_profiles/valve/index_controller", "").trackpad;
	{ // The parts, on either side of each border.
		CHECK(button(wand, RIGHT, 0, 0) == PadButton::RightStick && button(wand, LEFT, 0, 0) == PadButton::LeftStick);
		CHECK(button(wand, RIGHT, 0, -0.49f) == PadButton::RightStick && button(wand, RIGHT, 0, -0.51f) == PadButton::South && button(wand, LEFT, 0, -0.51f) == PadButton::West);
		CHECK(button(wand, RIGHT, 0, 0.49f) == PadButton::RightStick && button(wand, RIGHT, 0, 0.51f) == PadButton::East && button(wand, LEFT, 0, 0.51f) == PadButton::North);
		for (const float side: {-1.0f, 1.0f}) { // the quarters to the sides
			CHECK(button(wand, RIGHT, 0.61f * side, -0.6f) == PadButton::RightStick && button(wand, RIGHT, 0.59f * side, -0.6f) == PadButton::South);
			CHECK(button(wand, LEFT, 0.61f * side, 0.6f) == PadButton::LeftStick && button(wand, LEFT, 0.59f * side, 0.6f) == PadButton::North);
			CHECK(button(wand, LEFT, side, 0) == PadButton::LeftStick && button(mixed, RIGHT, side, -0.01f) == PadButton::South && button(mixed, RIGHT, side, 0.01f) == PadButton::East);
		}
		CHECK(button(mixed, RIGHT, 0, 0) == PadButton::South && button(mixed, LEFT, 0, -0.01f) == PadButton::West && button(mixed, LEFT, 0, 0.01f) == PadButton::North);
		CHECK(button(index, LEFT, 1, 1) == PadButton::Start && button(index, RIGHT, 0, -1) == PadButton::Start && button(index, RIGHT, 0, 0) == PadButton::Start);
	}
	{ // It slides from one part to another while it is pressed, and on into a third: that is still the first press. The next one is another.
		Trackpad pad;
		CHECK(pad.Take(wand, RIGHT, {.on = true, .y = -0.8f, .press = 1}, 0).button == PadButton::South);
		for (const float y: {-0.3f, 0.3f, 0.8f}) {
			CHECK(pad.Take(wand, RIGHT, {.on = true, .y = y, .press = 1}, ms(200)).button == PadButton::South);
		}
		CHECK(pad.Take(wand, RIGHT, {.on = true, .y = 0.8f}, ms(210)).button == NO_BUTTON);
		CHECK(pad.Take(wand, RIGHT, {.on = true, .y = 0.8f, .press = 1}, ms(220)).button == PadButton::East);
		CHECK(pad.Take(wand, RIGHT, {.press = 1}, ms(230)).button == PadButton::East && pad.Take(wand, RIGHT, {}, ms(240)).button == NO_BUTTON); // the finger is said to be gone first
	}
	{ // One that tells how hard is pressed from a mark on, and not let go just below it.
		Trackpad pad;
		const auto pressed = [&](float how) { return pad.Take(index, LEFT, {.on = true, .press = how}, 0).button == PadButton::Start; };
		CHECK(!pressed(0.6f) && pressed(0.7f) && pressed(0.55f) && !pressed(0.45f) && !pressed(0.6f));
	}
	{ // The stick: all of it at the border of the middle, and round.
		Trackpad pad;
		pad.Take(wand, LEFT, {.on = true, .x = 0.1f, .y = 0.2f}, 0);
		auto is = pad.Take(wand, LEFT, {.on = true, .x = 0.1f, .y = 0.2f}, ms(100));
		CHECK(Near(is.stick_x, 0.2f) && Near(is.stick_y, 0.4f) && is.button == NO_BUTTON);
		is = pad.Take(wand, LEFT, {.on = true, .y = 0.5f}, ms(110));
		CHECK(Near(is.stick_y, 1));
		is = pad.Take(wand, LEFT, {.on = true, .x = 0.6f, .y = 0.8f}, ms(120));
		CHECK(Near(is.stick_x, 0.6f) && Near(is.stick_y, 0.8f));
		is = pad.Take(wand, LEFT, {.on = true, .x = 0.6f, .y = 0.8f, .press = 1}, ms(130)); // who walks already walks on during a press
		CHECK(Near(is.stick_y, 0.8f) && is.button == PadButton::North);
		is = pad.Take(wand, LEFT, {.on = true, .y = 0.49f}, ms(140));
		is = pad.Take(wand, LEFT, {.on = true, .y = 0.49f, .press = 1}, ms(150)); // to run: the stick pressed, and pushed as good as all the way
		CHECK(is.button == PadButton::LeftStick && is.stick_y > 0.97f);
		is = pad.Take(wand, LEFT, {.x = 0.6f, .y = 0.8f}, ms(160)); // nobody touches it: what it says is old
		CHECK(is.stick_x == 0 && is.stick_y == 0);
		pad.Take(mixed, LEFT, {.on = true, .y = 0.3f}, ms(170));
		CHECK(pad.Take(mixed, LEFT, {.on = true, .y = 0.3f}, ms(900)).stick_y == 0);
	}
	{ // A thumb that comes down and presses does not move the stick: not before, not during and not after it, until it moves itself.
		const auto rests = [&](Trackpad& pad, float x, float y, float press, int64_t at) {
			const auto is = pad.Take(wand, RIGHT, {.on = true, .x = x, .y = y, .press = press}, ms(at));
			return is.stick_x == 0 && is.stick_y == 0;
		};
		for (const auto& [x, y]: {std::pair {0.0f, -0.8f}, std::pair {0.4f, 0.1f}, std::pair {0.9f, 0.0f}}) { // on Cross; and on R3, in the middle and to the side
			Trackpad pad;
			CHECK(rests(pad, x, y, 0, 0) && rests(pad, x, y, 0, 60) && rests(pad, x, y, 1, 70) && rests(pad, x, y, 1, 900) && rests(pad, x, y, 0, 910) && rests(pad, x, y + 0.1f, 0, 2000));
			CHECK(!rests(pad, x, y + 0.25f, 0, 2010) && !rests(pad, x, y, 0, 2020)); // it moves: it steers, and so it stays
		}
		Trackpad border; // it trembles over the border of the middle
		CHECK(rests(border, 0, -0.52f, 0, 0) && rests(border, 0, -0.49f, 0, 11) && rests(border, 0, -0.53f, 0, 22) && rests(border, 0, -0.55f, 1, 33) && rests(border, 0, -0.55f, 1, 300));
		Trackpad held; // it holds the button, and then steers with the same thumb
		CHECK(rests(held, 0, 0.8f, 1, 0) && rests(held, 0, 0.8f, 1, 500) && !rests(held, 0.3f, 0.8f, 1, 510) && held.Take(wand, RIGHT, {.on = true, .x = 0.5f, .y = 0.7f, .press = 1}, ms(520)).button == PadButton::East);
		Trackpad waits; // it was no press
		CHECK(rests(waits, 0, -0.8f, 0, 200) && rests(waits, 0, -0.8f, 0, 299) && !rests(waits, 0, -0.8f, 0, 300));
		waits.Take(wand, RIGHT, {}, ms(400));
		CHECK(rests(waits, 0, 0.4f, 0, 410) && !rests(waits, 0, 0.65f, 0, 420)); // or it slides on at once
		Trackpad late; // that it is there is said before where it is
		CHECK(rests(late, 0, 0, 0, 0) && rests(late, 0, -0.8f, 0, 11) && rests(late, 0, -0.8f, 1, 50) && rests(late, 0, -0.8f, 1, 200));
	}
}

// What this machine says a headset's software is.
void Software() {
#ifdef __linux__
	const char* const was    = std::getenv("XR_RUNTIME_JSON");
	const std::string before = was != nullptr ? was : "";
	const auto        folder = std::filesystem::absolute(OwnName("headset-tests-config"));
	const auto        at     = folder / "openxr/1";
	std::filesystem::create_directories(at);
	unsetenv("XR_RUNTIME_JSON");
	setenv("XDG_CONFIG_HOME", folder.c_str(), 1);
	std::ofstream(at / "active_runtime.json") << "for all";
	CHECK(NamedRuntime() == "for all");
#if defined(__aarch64__)
	std::ofstream(at / "active_runtime.aarch64.json") << "for this one";
#else
	std::ofstream(at / "active_runtime.x86_64.json") << "for this one";
#endif
	CHECK(NamedRuntime() == "for this one"); // as on a Steam Frame, where there may be no other
	std::filesystem::remove(at / "active_runtime.json");
	CHECK(NamedRuntime() == "for this one");
	setenv("XDG_CONFIG_HOME", (folder / "nothing").c_str(), 1);
	setenv("XDG_CONFIG_DIRS", ("/nowhere:" + folder.string()).c_str(), 1);
	CHECK(NamedRuntime() == "for this one");
	std::filesystem::remove_all(folder);
	unsetenv("XDG_CONFIG_HOME");
	unsetenv("XDG_CONFIG_DIRS");
	was != nullptr ? setenv("XR_RUNTIME_JSON", before.c_str(), 1) : 0;
#endif
}

void Small() {
	const PictureSize hd {1920, 1080}, uhd {3840, 2160};
	CHECK(RoomPipes::SizeFor(hd, 0) == hd && RoomPipes::SizeFor(hd, 1000) == hd && RoomPipes::SizeFor(uhd, 1500) == uhd && RoomPipes::SizeFor(hd, 1) == (PictureSize {16, 9}));
	// A headset that asks for 1728 and sees far to the sides: 752 of them for what hangs there. It was 960 wide then.
	CHECK(RoomPipes::SizeFor(hd, 751.6f) == hd && RoomPipes::SizeFor(uhd, 751.6f) == (PictureSize {2240, 1260}));
	CHECK(IsSteamVr("C:\\Program Files (x86)\\Steam\\steamapps\\common\\SteamVR\\steamxr_win64.json") && IsSteamVr("{\"runtime\": {\"name\": \"SteamVR\"}}"));
	CHECK(!IsSteamVr("/usr/share/openxr/1/openxr_monado.json") && !IsSteamVr(""));
}

// What is measured of a runtime that says `said` while its display runs at `runs`, both in Hz. Each picture is let through up to a millisecond early or late,
// each `misses`th one comes a refresh later, and for so many ms of each refresh we work.
uint32_t Measured(uint32_t said, double runs, uint32_t misses = 0, double works_ms = 2, uint32_t seconds = 3) {
	TrueRate         rate;
	std::minstd_rand random(7);
	double           at   = 0;
	double           last = 0;
	for (uint32_t i = 1; at < seconds * 1e6; i++) {
		at += 1e6 / runs * (misses != 0 && i % misses == 0 ? 2 : 1);
		const double let = at + static_cast<double>(random() % 2000) - 1000;
		rate.Let(static_cast<uint64_t>(let - last), static_cast<uint64_t>(works_ms * 1000), said * 1000);
		last = let;
	}
	return rate.Rate();
}

void Rates() {
	const auto about = [](uint32_t rate, double hz) { return std::abs(rate / 1000.0 - hz) < hz * 0.01; };
	CHECK(Measured(120, 120) == 120000 && Measured(120, 119.88) == 120000 && Measured(90, 90, 3) == 90000); // as it was said, to the last bit
	CHECK(about(Measured(120, 72), 72) && about(Measured(120, 72, 5), 72) && about(Measured(120, 72, 2), 72) && about(Measured(90, 80), 80) && about(Measured(120, 72, 0, 7), 72));
	CHECK(Measured(120, 60) == 120000 && Measured(120, 40) == 120000); // only each second or third one is ours
	CHECK(Measured(120, 72, 0, 8) == 0 && Measured(120, 72, 0, 2, 0) == 0); // we were too slow ourselves; nothing came yet
	TrueRate rate; // two rounds have to say the same, a pause does not count, and with another word all begins anew
	const auto let = [&](uint32_t count, uint64_t apart_us, uint32_t said) {
		for (uint32_t i = 0; i < count; i++) {
			rate.Let(apart_us, 1000, said);
		}
	};
	let(40, 13889, 120000);
	CHECK(rate.Rate() == 0);
	let(1, 5000000, 120000);
	let(40, 13889, 120000);
	CHECK(about(rate.Rate(), 72));
	let(40, 8333, 120000);
	CHECK(about(rate.Rate(), 72));
	let(200, 8333, 120000);
	CHECK(rate.Rate() == 120000);
	let(1, 13889, 72000);
	CHECK(rate.Rate() == 0);
}

// The size of the eyes' images goes by the time that the card has for them.
void Sizes() {
	constexpr uint32_t AT_72 = 13889, AT_120 = 8333;
	EyeSize            size;
	uint64_t           now    = SECOND_US;
	uint32_t           others = 0; // changes
	const auto         play   = [&](uint32_t pictures, uint32_t unpack_us, double draw_us, uint32_t refresh_us) { // `draw_us`: at the headset's own size
		others = 0;
		for (uint32_t i = 0; i < pictures; i++) {
			const double area = size.Eighths() * size.Eighths() / 64.0;
			others += size.Took(unpack_us, static_cast<uint32_t>(draw_us * area), refresh_us, now += 16667) ? 1 : 0;
		}
		return size.Eighths();
	};
	size.Begin(12);
	CHECK(size.Eighths() == 8 && play(31, 3200, 2000, AT_72) == 8 && play(1, 3200, 2000, AT_72) == 12); // one round, and there is time
	CHECK(play(2000, 3200, 2000, AT_72) == 12 && others == 0);
	CHECK(play(64, 3200, 2000, AT_120) == 8 && others == 1); // less time: back at once, and it stays there
	CHECK(play(2000, 3200, 2000, AT_120) <= 9 && others <= 1);
	size.Begin(12);
	CHECK(play(64, 3200, 1500, AT_120) == 9 && play(64, 1000, 1500, AT_120) == 12); // in between
	size.Begin(12);
	CHECK(play(2000, 6000, 3000, AT_120) == 8 && others == 0); // too much even so: never less than the headset's own
	size.Begin(EyeSize::OWN);
	CHECK(play(100, 100, 100, AT_72) == 8);
	size.Begin(12);
	CHECK(play(100, 100, 0, AT_72) == 8); // a card that does not tell
	for (int i = 0; i < 200; i++) { // one slow picture of ten is no reason
		size.Took(1000, i % 10 == 0 ? 30000 : 1500, AT_72, now += 16667);
	}
	CHECK(size.Eighths() == 12);
	// A card that is slower the more it has to do than it has seemed: it is tried again ever more rarely.
	size.Begin(12);
	others = 0;
	for (uint32_t i = 0; i < 60 * 3600; i++) { // an hour
		others += size.Took(3000, size.Eighths() > 8 ? 12000 : 2000, AT_72, now += 16667) ? 1 : 0;
	}
	CHECK(others >= 4 && others <= 20);
}

// What the grips tell, for the report.
void Grips() {
	const auto rest = [](GripNotes& notes, GripNotes::Grip now, int count) {
		bool enough = false;
		for (int i = 0; i < count; i++) {
			enough = notes.See(now);
		}
		return enough;
	};
	const auto says = [](const GripNotes& notes, const char* what) {
		const bool is = notes.Line().find(what) != std::string::npos;
		is ? void() : static_cast<void>(std::printf("%s\n", notes.Line().c_str()));
		return is;
	};
	{ // One with two stages, on which a hand rests all the time.
		GripNotes       notes;
		GripNotes::Grip grip {.feels = true, .stages = true};
		CHECK(!rest(notes, grip, 1000)); // nobody holds it
		grip.touched = true;
		grip.value   = 0.03f;
		CHECK(!rest(notes, grip, 1));
		grip.value = 0.25f;
		CHECK(!rest(notes, grip, 299));
		grip.value = 0.7f;
		CHECK(!rest(notes, grip, 100));
		grip.value  = 0.8f;
		grip.second = true;
		CHECK(!rest(notes, grip, 1));
		grip.value = 1;
		CHECK(!rest(notes, grip, 500)); // pressed on it does not count as held
		grip.value  = 0.75f;
		grip.second = false;
		CHECK(rest(notes, grip, 1));
		CHECK(says(notes, "felt from 0.03 on;") && says(notes, " 0.2: 75 %,") && says(notes, "the most was 1.00;") && says(notes, "pressed at 0.80 and let go at 0.75"));
	}
	{ // The second stage never comes. And one that has none, and feels nothing.
		GripNotes notes;
		bool      enough = false;
		int       pulls  = 0;
		for (; pulls < 20 && !enough; pulls++) {
			rest(notes, {.feels = true, .touched = true, .value = 0.9f, .stages = true}, 100);
			enough = rest(notes, {.feels = true, .touched = true, .value = 0.1f, .stages = true}, 1);
		}
		CHECK(pulls == 10 && says(notes, "10 pulls did not press the second stage"));
		GripNotes plain;
		CHECK(!rest(plain, {.value = 1}, 400) && rest(plain, {}, 1) && says(plain, "it feels no finger;") && says(plain, "it has no second stage"));
	}
}

// ---- What the runtime does, for the report

// Something that moves and turns about all axes, and its speeds as they are.
MadeUpHeadset::Moved Waved(double at) {
	const auto  turned = [](double t) {
		const auto about = [](size_t axis, double angle) {
			Pose p;
			p.orientation       = {0, 0, 0, static_cast<float>(std::cos(angle / 2))};
			p.orientation[axis] = static_cast<float>(std::sin(angle / 2));
			return p;
		};
		return Joined(Joined(about(1, 1 + 0.4 * std::sin(5 * t)), about(0, 0.8 + 0.4 * std::sin(4 * t + 1))), about(2, 0.4 * std::sin(6 * t + 2)));
	};
	const auto            f = [](double x) { return static_cast<float>(x); };
	MadeUpHeadset::Moved  now;
	now.pose          = turned(at);
	now.pose.position = {f(0.2 * std::sin(5 * at)), f(1.3 + 0.2 * std::sin(4 * at + 1)), f(-0.3 + 0.2 * std::sin(6 * at + 2))};
	now.speed         = {f(std::cos(5 * at)), f(0.8 * std::cos(4 * at + 1)), f(1.2 * std::cos(6 * at + 2))};
	const auto step   = Joined(turned(at + 0.005), Inverse(turned(at - 0.005))).orientation;
	const float side  = step[3] < 0 ? -200.0f : 200.0f; // twice the sine of half the angle, in 0.01 s
	now.turning       = {step[0] * side, step[1] * side, step[2] * side};
	return now;
}

void Speeds() {
	using Change = std::function<Vector3(const Vector3&, const Pose&)>;
	const auto says = [](const Change& change, double begins = 1) {
		SpeedCheck  check;
		std::string all;
		for (double at = begins; at < begins + 20 && !check.IsDone(); at += 1.0 / 90) {
			const auto now   = Waved(at);
			const bool leaps = at > begins + 0.3 && at < begins + 0.31; // it was seen somewhere else for a moment
			const Pose pose  = leaps ? Pose {now.pose.orientation, {40, 0, 0}} : now.pose;
			for (const auto& line: check.See({.at_s = at, .pose = pose, .speed = change(now.speed, now.pose), .turning = change(now.turning, now.pose), .placed = true, .turned = true})) {
				all += line.empty() ? "" : line + "\n";
			}
		}
		begins == 1 ? static_cast<void>(std::printf("%s", all.c_str())) : void();
		return all;
	};
	const auto both = [](const std::string& said, const std::string& what) {
		return said.find("the speed " + what) != std::string::npos && said.find("the turning speed " + what) != std::string::npos;
	};
	CHECK(both(says([](const Vector3& v, const Pose&) { return v; }), "agrees with the change of place, "));
	CHECK(both(says([](const Vector3& v, const Pose&) { return Vector3 {2 * v[0], 2 * v[1], 2 * v[2]}; }), "has the right way, and is "));
	CHECK(both(says([](const Vector3&, const Pose&) { return Vector3 {}; }), "is valid but zero"));
	CHECK(both(says([](const Vector3& v, const Pose&) { return Vector3 {-v[0], -v[1], -v[2]}; }), "has the wrong sign"));
	CHECK(both(says([](const Vector3& v, const Pose& p) { return Turned(Inverse(p).orientation, v); }), "is in its own axes"));
	CHECK(both(says([](const Vector3& v, const Pose&) { return Vector3 {v[0], v[2], -v[1]}; }), "has wrong axes: x is given as x, y is given as -z, z is given as y"));
	CHECK(says([](const Vector3&, const Pose&) { return Vector3 {NAN, 0, 0}; }).empty()); // no number at all
	for (int i = 2; i < 40; i++) { // wherever in its way it is seen first
		const double begins = i * 1.37;
		CHECK(both(says([](const Vector3& v, const Pose&) { return v; }, begins), "agrees with the change of place, "));
		CHECK(both(says([](const Vector3& v, const Pose& p) { return Turned(Inverse(p).orientation, v); }, begins), "is in its own axes"));
	}
	SpeedCheck rests; // whatever is given for it
	for (int i = 0; i < 9000; i++) {
		const auto lines = rests.See({.at_s = i / 90.0, .pose = {}, .speed = {1, 1, 1}, .turning = {1, 1, 1}, .placed = true, .turned = true});
		CHECK(lines[0].empty() && lines[1].empty());
	}
}

// Whatever flickers, the report has room for the rest; and how it is in the end stands in it, with the number of changes that do not.
void Bounds() {
	constexpr uint64_t MS   = 1000;
	const auto         seen = [](XrSpaceLocationFlags flags) { return Sight {.flags = flags}; };
	const auto         left = [](const std::string& line) {
		const auto at = line.find(" changes before this");
		return at == std::string::npos ? 0ul : std::strtoul(line.c_str() + line.find_last_of(" (", at - 1) + 1, nullptr, 10);
	};
	auto* const nowhere = XrSpace {};
	{
		HeadsetFacts  facts;
		uint64_t      now     = SECOND_US;
		size_t        lines   = 0;
		unsigned long counted = 0;
		std::string   last;
		const auto    take = [&] {
			for (const auto& line: facts.Take()) {
				lines++;
				counted += 1 + left(line);
				last = line;
			}
		};
		unsigned long changes = 0;
		for (; now < 601 * SECOND_US; now += 11 * MS) { // ten minutes
			facts.At(now);
			facts.See(HeadsetFacts::Device::Left, HeadsetFacts::Grip::There, seen(changes % 2 == 0 ? PLACED : TURNED), nowhere, 1);
			changes++;
			take();
		}
		std::printf("%lu changes in ten minutes, %zu lines, the last: %s\n", changes, lines, last.c_str());
		CHECK(changes > 50000 && lines > 20 && lines < 60);
		facts.See(HeadsetFacts::Device::Left, HeadsetFacts::Grip::Missing, seen(0), nowhere, 1); // and then it rests
		changes++;
		const size_t before = lines;
		for (const uint64_t end = now + 300 * SECOND_US; now < end; now += 11 * MS) {
			facts.At(now);
			facts.See(HeadsetFacts::Device::Left, HeadsetFacts::Grip::Missing, seen(0), nowhere, 1);
			take();
		}
		CHECK(lines == before + 1 && last.starts_with("left hand: grip not active; orientation not valid") && last.find("(so for ") != std::string::npos && counted == changes);
		facts.Finish();
		CHECK(facts.Take().empty());
	}
	{ // At the end nothing waits any more.
		HeadsetFacts facts;
		facts.At(SECOND_US);
		for (int i = 0; i < 100; i++) {
			facts.Room("ROOM " + std::to_string(i), {});
		}
		CHECK(facts.Take().size() == 10);
		facts.Finish();
		const auto rest = facts.Take();
		CHECK(rest.size() == 1 && rest[0] == "room: ROOM 99 (so for 0.0 s; 89 changes before this were left out)");
	}
	{ // Another session is told as the first one was, however much there was in that; and the same of both hands at once is one line.
		HeadsetFacts facts;
		for (int session = 0; session < 3; session++) {
			facts.At((session + 1) * SECOND_US);
			facts.Begin(true);
			for (int i = 0; i < 200; i++) {
				for (const auto device: {HeadsetFacts::Device::Left, HeadsetFacts::Device::Right}) {
					facts.See(device, HeadsetFacts::Grip::There, seen(i % 2 == 0 ? PLACED : TURNED), nowhere, 1);
				}
				const auto lines = facts.Take();
				CHECK(i == 0 ? std::ranges::any_of(lines, [](const std::string& l) { return l.starts_with("both hands: grip active; orientation valid; position valid; no speeds"); }) : lines.size() == (i < 10 ? 1 : 0));
			}
			facts.See(HeadsetFacts::Device::Right, HeadsetFacts::Grip::Missing, seen(0), nowhere, 1);
			facts.Finish();
			const auto rest = facts.Take();
			CHECK(rest.size() == 2 && rest[0].starts_with("left hand: grip active") && rest[1].starts_with("right hand: grip not active"));
		}
	}
	{ // All at once, for days.
		HeadsetFacts facts;
		size_t       bytes = 0;
		std::string  last;
		for (uint64_t i = 0; i < 400000; i++) {
			facts.At((i + 1) * SECOND_US);
			facts.State(i % 2 == 0 ? XR_SESSION_STATE_VISIBLE : XR_SESSION_STATE_FOCUSED);
			facts.Worn(i % 2 == 0, true);
			for (const auto device: {HeadsetFacts::Device::Left, HeadsetFacts::Device::Right, HeadsetFacts::Device::Head}) {
				facts.See(device, HeadsetFacts::Grip::There, seen(i % 2 == 0 ? PLACED : TURNED), nowhere, 1);
			}
			facts.Room(i % 2 == 0 ? "A" : "B", {});
			facts.Moves({XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING}, 0);
			for (const auto& line: facts.Take()) {
				bytes += line.size();
				last = line;
			}
		}
		CHECK(bytes > HeadsetFacts::MOST_BYTES / 2 && bytes < HeadsetFacts::MOST_BYTES + 200 && last.starts_with("no more of this is written down"));
	}
}

// The controllers as a pad and as a pointer.
void Buttons() {
	const Plane            pages {.centre = {{0, 0, 0, 1}, {0, 0, -2.4f}}, .width = 3, .height = 1.7f};
	const auto             bit = [](PadButton b) { return 1u << static_cast<uint32_t>(b); };
	MadeUpPadsLink         link;
	ControllerPad          pad(3);
	std::vector<PageEvent> events;
	uint64_t               at = SECOND_US;
	ControllersNow         now;
	const auto             take = [&](bool focused = true) {
		events.clear();
		pad.Take(now, focused, pages, at += 11000, events);
		pad.Serve(link);
	};
	const auto has = [&](PageEvent::Kind kind) { return std::ranges::any_of(events, [&](const PageEvent& e) { return e.kind == kind; }); };
	const auto state = [&] { const auto of = link.Of(3); return of.states.empty() ? PadState {} : of.states.back(); };
	const auto known = [&] { return link.Of(3).description.has_value(); };
	link.Connect();
	take();
	CHECK(!pad.IsThere() && !known());

	// Touch: one menu button.
	now.profile = "/interaction_profiles/oculus/touch_controller";
	for (auto& hand: now.hands) {
		hand = {.there = true, .grip = Pose {}, .aim = Pose {}, .grip_is = GripKind::Value};
	}
	now.hands[LEFT].has    = bit(PadButton::Start);
	now.hands[RIGHT].has   = bit(PadButton::South);
	now.hands[LEFT].feels  = PART_STICK;
	now.hands[RIGHT].feels = PART_A | PART_THUMB_REST;
	take();
	const auto about = [&] { return link.Of(3).description.value_or(PadDescription {}); };
	CHECK((about().hand_buttons == std::array {bit(PadButton::Start), bit(PadButton::South)}) && (about().hand_feels == std::array<uint32_t, 2> {PART_STICK, PART_A | PART_THUMB_REST}));
	CHECK((about().hand_grips == std::array {GripKind::Value, GripKind::Value}));
	// Options held for a second: once.
	now.held = bit(PadButton::Start);
	take();
	CHECK(!pad.TakeHeld(at + OPTIONS_HOLD_US - 1) && pad.TakeHeld(at + OPTIONS_HOLD_US) && !pad.TakeHeld(at + 9 * OPTIONS_HOLD_US));
	now.held = 0;
	take();
	CHECK(!pad.TakeHeld(at + 9 * OPTIONS_HOLD_US));
	// A finger that rests there does nothing on the pages, and the title does not hear of it.
	now.hands[RIGHT].felt = PART_THUMB_REST;
	take();
	CHECK((state().felt == std::array<uint32_t, 2> {}) && std::ranges::all_of(events, [](const PageEvent& e) { return e.kind == PageEvent::Kind::Point; }));
	CHECK(pad.IsThere() && known() && link.Of(3).description->profile.data() == now.profile && link.Of(3).description->can == (PAD_GYRO | PAD_HAPTICS | PAD_MOTORS));
	CHECK(pad.Pointing() && Near(pad.Pointing()->to, {0, 0, -2.4f}) && has(PageEvent::Kind::Point));
	// While the pages have them nothing of it is the title's.
	now.held                 = bit(PadButton::South);
	now.hands[RIGHT].trigger = 1;
	now.hands[LEFT].squeeze  = 1;
	take();
	CHECK(state().held == 0 && state().triggers[1] == 0 && state().grips[0] == 0 && has(PageEvent::Kind::PointerPress) && has(PageEvent::Kind::Press));
	take();
	CHECK(!has(PageEvent::Kind::PointerPress) && !has(PageEvent::Kind::Press)); // once
	pad.ToTitle(true);
	take();
	CHECK(state().held == 0 && state().triggers[1] == 0 && state().grips[0] == 0); // what was held then has to be pressed anew
	CHECK((state().felt == std::array<uint32_t, 2> {0, PART_THUMB_REST}) && state().presses == PadState {}.presses); // but a finger is where it is, and no press
	now.held                 = 0;
	now.hands[RIGHT].trigger = 0;
	now.hands[LEFT].squeeze  = 0.45f;
	take();
	CHECK(state().grips[0] == 0); // it is not let go yet
	now.hands[LEFT].squeeze = 0.35f; // a hand goes on resting on it
	now.hands[LEFT].second  = 1;
	take();
	CHECK(state().grips[0] == 0 && state().second_stages[0] == 0);
	now.hands[LEFT].second = 0;
	take();
	CHECK(state().grips[0] == 11468 && state().second_stages[0] == 0);
	now.hands[LEFT].second = 1;
	take();
	CHECK(state().second_stages[0] == 32767);
	now.hands[LEFT].second = 0;
	now.held                 = bit(PadButton::South) | bit(PadButton::LeftShoulder);
	now.hands[RIGHT].trigger = now.hands[LEFT].squeeze = 1;
	now.hands[LEFT].stick_x                            = -1;
	now.hands[LEFT].stick_y                            = 1;
	take();
	CHECK(state().IsHeld(PadButton::South) && state().IsHeld(PadButton::LeftShoulder) && state().triggers[1] == 32767 && state().grips[0] == 32767);
	CHECK(state().sticks[0] == -32767 && state().sticks[1] == -32767); // up is negative there
	now.held = 0;
	take();
	const auto menu = [&](uint32_t with) { // which button it is with others held
		now.held = with;
		take();
		now.held = with | bit(PadButton::Start);
		take();
		now.held = bit(PadButton::Start); // and it stays that one
		take();
		const uint32_t is = state().held;
		now.held          = 0;
		take();
		return is;
	};
	CHECK(menu(0) == bit(PadButton::Start) && menu(bit(PadButton::LeftStick)) == bit(PadButton::Start) && menu(bit(PadButton::RightStick)) == bit(PadButton::Back));
	CHECK(!pad.TakeChord() && menu(bit(PadButton::LeftShoulder) | bit(PadButton::RightShoulder)) == 0 && pad.TakeChord() && !pad.TakeChord());
	// With the left stick it opens the emulator's menu, which hears of both, whichever comes first.
	for (const PadButton first: {PadButton::LeftStick, PadButton::Start}) {
		now.held = bit(first);
		take();
		CHECK(state().held == now.held);
		now.held = bit(PadButton::LeftStick) | bit(PadButton::Start);
		take();
		CHECK(state().held == now.held);
		now.held = 0;
		take();
	}
	for (const bool shapes: {false, true}) { // how the pages call its buttons
		now.shapes = shapes;
		now.held   = bit(PadButton::South);
		take();
		CHECK(std::ranges::any_of(events, [&](const PageEvent& e) { return e.kind == PageEvent::Kind::Press && e.pad == (shapes ? PadLook::PlayStation : PadLook::Xbox); }));
		now.held = 0;
		take();
	}
	// A and B, X and Y swapped: held and felt, for the title and on the pages. The press that has changed the setting stays what it was.
	now.held = bit(PadButton::South);
	take();
	pad.Swap(true);
	take();
	CHECK(state().held == bit(PadButton::South) && !has(PageEvent::Kind::Back) && !has(PageEvent::Kind::Press));
	now.held = 0;
	take();
	now.held              = bit(PadButton::South) | bit(PadButton::North) | bit(PadButton::LeftShoulder);
	now.hands[RIGHT].felt = PART_A | PART_THUMB_REST;
	now.hands[LEFT].felt  = PART_Y;
	take();
	CHECK(state().held == (bit(PadButton::East) | bit(PadButton::West) | bit(PadButton::LeftShoulder)) && (state().felt == std::array<uint32_t, 2> {PART_X, PART_B | PART_THUMB_REST}));
	CHECK(has(PageEvent::Kind::Back) && has(PageEvent::Kind::Press)); // the lower one on the right, the upper one on the left
	now.held = 0;
	take();
	now.held = bit(PadButton::East);
	take();
	CHECK(state().held == bit(PadButton::South) && has(PageEvent::Kind::Press) && !has(PageEvent::Kind::Back));
	now.held              = 0;
	now.hands[RIGHT].felt = PART_THUMB_REST;
	now.hands[LEFT].felt  = 0;
	pad.Swap(false);
	take();
	// No menu button arrives: both sticks pressed at once stand in for it, with the grips for what it is with a stick. With a kind that has one they are just that.
	const uint32_t both   = bit(PadButton::LeftStick) | bit(PadButton::RightStick);
	const auto     sticks = [&](uint32_t grips, PadButton first = PadButton::LeftStick, uint64_t later_us = 100000) { // what the title has then
		now.held = grips;
		take();
		now.held = grips | bit(first);
		take();
		CHECK(state().held == now.held); // whoever presses one is not to wait
		at += later_us;
		now.held = grips | both;
		take();
		const uint32_t is = state().held & ~grips;
		now.held          = grips | bit(first);
		take();
		CHECK((state().held & both) == (is == both ? bit(first) : 0)); // the one that is let go last is no press of its own
		now.held = 0;
		take();
		CHECK(state().held == 0);
		return is;
	};
	CHECK(sticks(0) == both);
	CHECK(pad.ToPanel() == PanelWay {PanelWay::By::Grips});
	now.no_menu = true;
	for (const PadButton first: {PadButton::LeftStick, PadButton::RightStick}) {
		CHECK(sticks(0, first) == bit(PadButton::Start) && sticks(bit(PadButton::RightShoulder), first) == bit(PadButton::Back));
		CHECK(sticks(bit(PadButton::LeftShoulder), first) == (bit(PadButton::Start) | bit(PadButton::LeftStick)));
		CHECK(!pad.TakeChord() && sticks(0, first, 300000) == both); // the second one so late is meant for the title
	}
	now.held = bit(PadButton::LeftShoulder) | bit(PadButton::RightShoulder);
	take();
	now.held |= both;
	take();
	CHECK(state().held == 0 && pad.TakeChord() && !pad.TakeChord());
	now.held = 0;
	take();
	now.held = both; // both in one look, and one of them again while the other stays down
	take();
	CHECK(state().held == bit(PadButton::Start));
	now.held = bit(PadButton::RightStick);
	take();
	now.held = both;
	take();
	CHECK(state().held == bit(PadButton::Start));
	now.held = 0;
	take();
	CHECK(pad.ToPanel() == PanelWay {PanelWay::By::Sticks});
	now.no_menu = false;
	// The Steam Frame's have both, and a cross.
	now.hands[LEFT].has |= bit(PadButton::Back) | bit(PadButton::Up);
	CHECK(menu(bit(PadButton::LeftStick)) == bit(PadButton::Start));
	now.held = bit(PadButton::Up);
	take();
	CHECK(std::ranges::any_of(events, [](const PageEvent& e) { return e.kind == PageEvent::Kind::Move && e.direction == Direction::Up && e.down && e.pad == PadLook::Steam; }));

	// The headset's own menu is open: all is let go, and the pad stays, with all that it has. Then the controllers are switched off.
	const auto is = about();
	CHECK(state().felt[RIGHT] == PART_THUMB_REST);
	now = {};
	for (int i = 0; i < 200; i++) {
		take(false);
	}
	CHECK(state().held == 0 && state().sticks[0] == 0 && known() && !pad.Pointing() && (state().felt == std::array<uint32_t, 2> {}) && about() == is);
	for (int i = 0; i < 200; i++) {
		take();
	}
	CHECK(!known() && !pad.IsThere());
	now.hands[LEFT] = {.there = true, .grip = Pose {}}; // one, and where it points is not known: as it is held, then
	take();
	CHECK(known() && pad.Pointing());
	now.hands[LEFT] = {.there = true}; // it is not seen
	take();
	CHECK(known() && !pad.Pointing());
	link.Connect();
	take();
	CHECK(known() && state().presses[0] == 0); // counted anew
	now.profile = "/interaction_profiles/khr/simple_controller"; // another kind, and only one of them is on
	take();
	CHECK((about().hand_buttons == std::array<uint32_t, 2> {}) && (about().hand_feels == std::array<uint32_t, 2> {}));
}

// ---- What the eyes see

std::filesystem::path g_folder; // for how the card unpacks; empty: the usual way

struct Stage {
	MadeUpCoder&                   coder;
	MadeUpHeadset                  headset;
	MadeUpFeed                     feed;
	std::unique_ptr<HeadsetScreen> screen = MakeHeadsetScreen(MadeUpHeadset::Way());
	HeadsetLook                    look;
	Error                          error;
	bool                           begun = false;

	explicit Stage(MadeUpCoder& c, const MadeUpHeadset::Wish& wish = {}, ReportFile* report = nullptr): coder(c), headset(wish) {
		screen->Use(report, g_folder);
		screen->PretendTook(40000, 60000); // a processor that draws, and has other work as well, takes now less and now more: time for the largest eyes at 2 Hz, and for none at 20
		begun = screen->Begin(nullptr, feed, error);
		if (!begun) {
			std::printf("the headset does not begin: %s\n", error.Text());
		}
	}
	~Stage() {
		screen->End();
		CHECK(headset.Broken().empty());
	}
	MadeUpPicture Coded(const MadeUpVideo& video, uint32_t frame, const std::optional<Pose>& head = {}, const Lenses& lenses = {}) {
		MadeUpPicture picture;
		CHECK(coder.Make(video, frame, MUCH, picture));
		picture.facts.head = head;
		if (lenses != Lenses {}) {
			picture.facts.lenses = lenses;
		}
		picture.facts.headset_state = look.state.number;
		return picture;
	}
	bool Step(bool title = true, ImDrawData* pages = nullptr) {
		const bool goes_on = screen->Look(look, error) && screen->Draw(title, pages, error);
		CHECK(goes_on);
		return goes_on;
	}
	void Steps(int count, bool title = true) {
		for (int i = 0; i < count; i++) {
			Step(title);
		}
	}
	bool Until(const std::function<bool()>& is_so, uint64_t most_us = 10 * SECOND_US) {
		for (const uint64_t end = NowUs() + most_us; !is_so();) {
			if (NowUs() > end || !Step()) {
				return false;
			}
		}
		return true;
	}
};

const Lenses LENSES = {std::tan(0.94f), std::tan(0.70f), std::tan(0.78f), std::tan(0.78f), 0.032f}; // of the made-up headset

using Colour3 = std::array<float, 3>;

double Decibels(double sum, double count) {
	return 10 * std::log10(255.0 * 255.0 / std::max(sum / count, 1e-6));
}

// How likeness what the eye sees comes to a function of the place in it: dB. What it leaves out does not count.
double Near(const Seen& seen, const std::function<std::optional<Colour3>(float, float)>& want) {
	double sum = 0;
	double all = 0;
	for (uint32_t y = 0; y < seen.height; y++) {
		for (uint32_t x = 0; x < seen.width; x++) {
			const auto c = want((static_cast<float>(x) + 0.5f) / static_cast<float>(seen.width), (static_cast<float>(y) + 0.5f) / static_cast<float>(seen.height));
			const auto* p = &seen.rgba[(size_t {y} * seen.width + x) * 4];
			for (size_t k = 0; c && k < 3; k++) {
				const double off = p[k] - static_cast<double>((*c)[k]) * 255;
				sum += off * off;
				all++;
			}
		}
	}
	return all == 0 ? 0 : Decibels(sum, all);
}

// sRGB's numbers of what the PS VR2's panel shows for these: gamma 2.2, and P3's colours as far as BT.709 has them.
Colour3 ByThePanel(const Colour3& c) {
	const auto  light = [&](size_t k) { return std::pow(std::clamp(c[k], 0.0f, 1.0f), 2.2f); };
	const float r = light(0), g = light(1), b = light(2);
	Colour3     is = {1.224940f * r - 0.224940f * g, 1.042057f * g - 0.042057f * r, 1.098274f * b - 0.078636f * g - 0.019638f * r};
	for (float& one: is) {
		one = std::clamp(one, 0.0f, 1.0f);
		one = one <= 0.0031308f ? one * 12.92f : 1.055f * std::pow(one, 1 / 2.4f) - 0.055f;
	}
	return is;
}

double Alike(const Seen& a, const Seen& b) {
	double sum = 0;
	for (size_t i = 0; i < a.rgba.size(); i++) {
		const double off = static_cast<double>(a.rgba[i]) - b.rgba[i];
		sum += off * off;
	}
	return Decibels(sum, static_cast<double>(a.rgba.size()) * 0.75);
}

bool IsBlack(const uint8_t* p) {
	return p[0] < 2 && p[1] < 2 && p[2] < 2;
}

void FlatPicture(MadeUpCoder& coder) {
	Stage s(coder);
	s.headset.Head(Upright(0.4f, {0.3f, 1.65f, -0.2f}));
	s.Steps(3);
	CHECK(s.look.state.worn && s.look.state.lenses && Near(s.look.state.lenses->out, LENSES.out) && Near(s.look.state.lenses->eye_offset_m, 0.032f, 1e-4f));
	CHECK(s.headset.Layers().empty()); // nothing has come
	const MadeUpVideo video {.width = 1280, .height = 720, .marks = false};
	s.feed.Put(s.Coded(video, 40));
	s.Step();
	const auto layers = s.headset.Layers();
	CHECK(layers.size() == 1 && !layers[0].around && layers[0].width == 1280 && Near(layers[0].size[0], 3.2f) && Near(layers[0].size[1], 1.8f));
	// It hangs before the room's forward at the head's height, wherever the head looked when it was put on.
	CHECK(layers.size() == 1 && Near(layers[0].pose.position, {0, 1.65f, -2.5f}));
	s.headset.Head({{0, 0, 0, 1}, {0, 1.65f, 0}});
	s.Step();
	const auto seen = s.headset.See(0, 800, 800);
	const auto a    = s.headset.Find(0, {-1.6f, 1.65f + 0.9f, -2.5f});
	const auto b    = s.headset.Find(0, {1.6f, 1.65f - 0.9f, -2.5f});
	const double likeness = Near(seen, [&](float x, float y) -> std::optional<Colour3> {
		const float u = (x - a[0]) / (b[0] - a[0]);
		const float v = (y - a[1]) / (b[1] - a[1]);
		return u > 0.01f && u < 0.99f && v > 0.01f && v < 0.99f ? std::optional(MadeUpColour(video, 40, 0, u, v)) : std::nullopt;
	});
	std::printf("a flat picture in the room: %.1f dB\n", likeness);
	CHECK(likeness > 38 && IsBlack(seen.At(0.02f, 0.5f)) && IsBlack(seen.At(0.5f, 0.05f)));
	const auto before = s.screen->Figures().pictures;
	s.Steps(5);
	CHECK(s.screen->Figures().pictures == before && s.headset.Layers().size() == 1); // it stays
	s.Step(false);
	CHECK(s.headset.Layers().empty()); // the pages have the room
	s.Step();
	CHECK(s.headset.Layers().size() == 1);
	s.feed.Put(MadeUpPicture {}); // black
	s.Step();
	CHECK(s.headset.Layers().empty());

	// The player turns the chair and looks straight ahead anew.
	s.feed.Put(s.Coded(video, 41));
	s.headset.Head(Upright(-1.5707963f, {0.5f, 1.2f, 0.4f}));
	s.Until([&] { return false; }, 2100000); // (a runtime may say so by itself at the start)
	CHECK(!s.look.recentred);
	s.headset.Recentre();
	s.Step();
	CHECK(s.look.recentred && s.headset.Layers().size() == 1 && Near(s.headset.Layers()[0].pose.position, {3, 1.2f, 0.4f}));
	CHECK(s.look.state.head && Near(s.look.state.head->position, {0, 0, 0}) && s.look.state.seat_in_room && Near(s.look.state.seat_in_room->position, {0.5f, 1.2f, 0.4f}));
	s.Step();
	CHECK(!s.look.recentred);

	const auto can = s.screen->Can();
	CHECK(can.two_eyes && can.eyes_width == 3072 && can.eyes_height == 1536 && can.width == 1920 && can.height == 1080 && can.rate == 90000);
	CHECK(s.screen->PagesSize() == (PictureSize {1280, 720}) && s.screen->Name() == "Made-up headset by Made-up runtime 1.2.3");
}

// How far the head has to turn to look at the middle of the only plane, in radians.
float Aside(const Stage& s) {
	const auto layers = s.headset.Layers();
	if (layers.size() != 1) {
		return 9;
	}
	const auto  head = s.headset.InFront(0);
	const auto  look = s.headset.InFront(1);
	const auto& at   = layers[0].pose.position;
	float       dot = 0, length = 0;
	for (size_t i = 0; i < 3; i++) {
		dot += (look[i] - head[i]) * (at[i] - head[i]);
		length += (at[i] - head[i]) * (at[i] - head[i]);
	}
	return std::acos(std::clamp(dot / std::sqrt(length), -1.0f, 1.0f));
}

// A player anywhere in the room, or in none that is known, has the picture before him from the start; and it goes after one who sits down before the title is there.
void Seats(MadeUpCoder& coder) {
	const MadeUpVideo video {.width = 640, .height = 360, .marks = false};
	const auto        still = [](Stage& s, uint64_t us) { s.Until([] { return false; }, us); };
	for (const auto& [finds_room, knows_room]: {std::pair {true, true}, std::pair {false, true}, std::pair {true, false}}) {
		for (const float turned: {0.0f, 1.5707963f, 3.1415927f, -0.9f}) {
			for (const Vector3& place: {Vector3 {1.5f, 1.2f, 0.8f}, Vector3 {0, 1.6f, 0}, Vector3 {-20, 1.6f, 7}}) {
				Stage s(coder, {.knows_room = knows_room, .finds_room = finds_room});
				s.headset.Head(Upright(turned, place));
				s.feed.Put(s.Coded(video, 1));
				s.Steps(4);
				CHECK(Aside(s) < 0.01f && !s.look.recentred);
				CHECK(s.look.state.head && Near(s.look.state.head->position, {0, 0, 0}) && s.look.state.seat_in_room.has_value() == (finds_room && knows_room));
			}
		}
	}
	{ // A little beside the middle and turned the other way: each alone would not matter, and both together would hide it.
		Stage s(coder);
		s.headset.Head(Upright(-0.75f, {0.9f, 1.6f, 0}));
		s.feed.Put(s.Coded(video, 1));
		s.Steps(4);
		CHECK(Aside(s) < 0.01f);
	}
	{ // The room is found later: the seat stays where it is, and is known in there.
		Stage s(coder, {.finds_room = false});
		s.headset.Head(Upright(1, {2, 1.6f, 1}));
		s.feed.Put(s.Coded(video, 1));
		s.Steps(4);
		s.headset.FindRoom(true);
		s.screen->MayFollow(true);
		s.Steps(4);
		CHECK(Aside(s) < 0.01f && s.look.state.seat_in_room && Near(s.look.state.seat_in_room->position, {2, 1.6f, 1}));
	}
	Stage s(coder);
	s.headset.Head({{0, 0, 0, 1}, {0.2f, 1.7f, 0}});
	s.feed.Put(s.Coded(video, 1));
	s.Steps(4);
	const auto hangs = [&](const Vector3& where) { return s.headset.Layers().size() == 1 && Near(s.headset.Layers()[0].pose.position, where); };
	CHECK(hangs({0, 1.7f, -2.5f}));
	// While a title counts on it nothing moves by itself.
	const Pose sits = Upright(0.3f, {0.4f, 1.2f, 0.3f});
	s.headset.Head(sits);
	still(s, 2500000);
	CHECK(hangs({0, 1.7f, -2.5f}) && !s.look.recentred);
	// Else it follows, once the player has arrived: down, and in the same direction as before, which he can still see.
	s.screen->MayFollow(true);
	still(s, 1000000);
	CHECK(hangs({0, 1.7f, -2.5f}));
	CHECK(s.Until([&] { return s.look.recentred; }, SECOND_US) && hangs({0, 1.2f, -2.5f}));
	still(s, 2500000);
	CHECK(hangs({0, 1.2f, -2.5f}));
	// Somebody who walks is not followed on the way; then to a chair that looks the other way.
	for (int i = 0; i < 20; i++) {
		s.headset.Head(Upright(0.3f + static_cast<float>(i) * 0.12f, {0.1f * static_cast<float>(i), 1.7f, 0.1f * static_cast<float>(i)}));
		still(s, 100000);
		CHECK(hangs({0, 1.2f, -2.5f}));
	}
	s.headset.Head(Upright(2.6f, {2, 1.2f, 2}));
	CHECK(s.Until([&] { return s.look.recentred; }, 2 * SECOND_US) && Aside(s) < 0.01f);
	// A look around is no move, nor is one at the floor; not to find it any more is.
	s.headset.Head(Upright(2.6f + 1.2f, {2, 1.2f, 2}));
	still(s, 3500000);
	s.headset.Head(Joined(Upright(0, {2, 1.2f, 2}), {{-0.67f, 0, 0, std::sqrt(1 - 0.67f * 0.67f)}, {}}));
	still(s, 3500000);
	s.headset.Head(Upright(2.6f, {2, 1.2f, 2}));
	s.Step();
	CHECK(Aside(s) < 0.01f);
	s.headset.Head(Upright(2.6f - 1.6f, {2, 1.2f, 2}));
	still(s, 2500000);
	CHECK(Aside(s) > 0.5f);
	CHECK(s.Until([&] { return s.look.recentred; }, SECOND_US) && Aside(s) < 0.01f);
	// What the player wants counts at once, also right after that.
	s.headset.Head(Upright(0.5f, {2, 1.2f, 2}));
	s.headset.Recentre();
	s.Step();
	CHECK(s.look.recentred && Aside(s) < 0.01f);
}

// The player recentres while a title counts on the seat: in the headset's software, by either of its spaces, or in the title.
void Recentres(MadeUpCoder& coder) {
	const MadeUpVideo video {.width = 640, .height = 360, .marks = false};
	const auto        head_is = [](const Stage& s, const Vector3& where) { return s.look.state.head && Near(s.look.state.head->position, where) && Near(Heading(s.look.state.head->orientation), 0); };
	{
		Stage s(coder);
		s.headset.Head(Upright(0, {0, 1.6f, 0}));
		s.feed.Put(s.Coded(video, 1));
		s.Steps(4);
		// At the beginning a runtime may say so by itself.
		s.headset.SpaceMoves(XR_REFERENCE_SPACE_TYPE_STAGE, {}, 0);
		s.Steps(2);
		CHECK(!s.look.recentred && head_is(s, {0, 0, 0}));
		s.Until([] { return false; }, 2100000);

		// By the room's middle.
		s.headset.Head(Upright(1.2f, {0.6f, 1.3f, -0.3f}));
		s.Step();
		CHECK(!s.look.recentred && Aside(s) > 0.5f);
		s.headset.RecentreRoom();
		s.Step();
		CHECK(s.look.recentred && Aside(s) < 0.01f && head_is(s, {0, 0, 0}) && s.look.state.seat_in_room && Near(s.look.state.seat_in_room->position, {0, 1.3f, 0}));
		s.Step();
		CHECK(!s.look.recentred);

		// In the title, soon after it, and in the headset again: each counts, and once.
		s.headset.Head(Upright(-0.8f, {0.2f, 1.25f, 0.4f}));
		s.Step();
		CHECK(!s.look.recentred && Aside(s) > 0.5f);
		s.screen->Recentre();
		s.Step();
		CHECK(s.look.recentred && Aside(s) < 0.01f && head_is(s, {0, 0, 0}) && s.look.state.seat_in_room && Near(s.look.state.seat_in_room->position, {0.2f, 1.25f, 0.4f}));
		s.Step();
		CHECK(!s.look.recentred);
		s.headset.Head(Upright(0.7f, {0.3f, 1.3f, 0.1f}));
		s.headset.RecentreRoom();
		s.Step();
		CHECK(s.look.recentred && Aside(s) < 0.01f && head_is(s, {0, 0, 0}));

		// Both spaces at once: where the player looks counts, and not the room's middle.
		s.headset.Head(Upright(0.9f, {0.5f, 1.3f, 0.5f}));
		s.headset.Recentre();
		s.headset.SpaceMoves(XR_REFERENCE_SPACE_TYPE_STAGE, {}, 0);
		s.Step();
		CHECK(s.look.recentred && Aside(s) < 0.01f && head_is(s, {0, 0, 0}));

		// The room follows a little later: the seat hangs from it, and goes back to the player.
		s.headset.Head(Upright(-0.6f, {0.4f, 1.3f, -0.2f}));
		s.headset.RecentreRoom();
		s.Step();
		CHECK(s.look.recentred && Aside(s) < 0.01f && head_is(s, {0, 0, 0}));
		// It is said once more, and nothing has moved.
		s.headset.SpaceMoves(XR_REFERENCE_SPACE_TYPE_STAGE, {}, 0);
		for (int i = 0; i < 40; i++) {
			s.Step();
			CHECK(!s.look.recentred);
		}

		// The room's middle has moved, and not to the player: a runtime has found the room again, or this is another one. The seat stays.
		const auto seat = s.look.state.seat_in_room;
		for (const Pose& at: {Upright(0, {3, 1.3f, 2}), Upright(2.5f, {0, 1.3f, 0})}) {
			s.headset.Head(at);
			s.headset.SpaceMoves(XR_REFERENCE_SPACE_TYPE_STAGE, {}, 0);
			bool recentred = false;
			for (int i = 0; i < 40; i++) {
				s.Step();
				recentred = recentred || s.look.recentred;
			}
			CHECK(!recentred && seat && s.look.state.seat_in_room && Near(s.look.state.seat_in_room->position, seat->position));
		}
		s.headset.Head(Upright(0, {0, 1.3f, 0})); // (who comes there later has not recentred)
		s.Steps(3);
		CHECK(!s.look.recentred);
		s.headset.Head(Upright(2.5f, {3, 1.3f, 2}));
		s.headset.Recentre();
		s.Step();
		CHECK(s.look.recentred);

		// Who recentres where he is already.
		s.Until([] { return false; }, 600000);
		s.headset.RecentreRoom();
		s.Step();
		s.Until([] { return false; }, 1000000);
		s.headset.SpaceMoves(XR_REFERENCE_SPACE_TYPE_STAGE, {}, 0);
		CHECK(s.Until([&] { return s.look.recentred; }, SECOND_US) && head_is(s, {0, 0, 0}));

		// A runtime that says it some pictures before it is so.
		s.Until([] { return false; }, 600000);
		s.headset.Head(Upright(0.1f, {0.1f, 1.3f, 0.1f}));
		s.Steps(2);
		s.headset.Head(Upright(0.9f, {0.12f, 1.3f, 0.1f}));
		s.Steps(2);
		s.headset.SpaceMoves(XR_REFERENCE_SPACE_TYPE_STAGE, {}, 0);
		s.Steps(3);
		CHECK(!s.look.recentred);
		s.headset.RecentreRoom();
		s.Step();
		CHECK(s.look.recentred && head_is(s, {0, 0, 0}));

		// Nobody wears it: what was asked meanwhile is not done later.
		s.Until([] { return false; }, 600000);
		s.headset.TakeOff();
		CHECK(s.Until([&] { return !s.look.state.worn; }, 3 * SECOND_US));
		s.screen->Recentre();
		s.Steps(2);
		s.headset.Head(Upright(1.5f, {3, 1.3f, 2}));
		s.headset.PutOn();
		CHECK(s.Until([&] { return s.look.state.worn; }, 3 * SECOND_US));
		s.Steps(3);
		CHECK(!s.look.recentred && Aside(s) > 0.5f);

		// Put on again, near the middle, and the runtime finds the room: nobody has recentred. Nor while it is off.
		const auto never = [&](uint64_t us) { return !s.Until([&] { return s.look.recentred; }, us); };
		s.headset.TakeOff();
		CHECK(s.Until([&] { return !s.look.state.worn; }, 3 * SECOND_US));
		s.headset.Head(Upright(0.05f, {0.05f, 1.3f, 0}));
		s.headset.SpaceMoves(XR_REFERENCE_SPACE_TYPE_STAGE, {}, 0);
		s.Steps(2);
		s.headset.PutOn();
		CHECK(s.Until([&] { return s.look.state.worn; }, 3 * SECOND_US) && never(200000));
		s.headset.RecentreRoom();
		CHECK(never(SECOND_US));
	}
	{ // The seat is no place in the room, because that was not found: it stays when the room is.
		Stage s(coder, {.finds_room = false});
		s.headset.Head(Upright(1, {2, 1.6f, 1}));
		s.feed.Put(s.Coded(video, 1));
		s.Steps(4);
		s.Until([] { return false; }, 2100000);
		s.headset.FindRoom(true);
		s.headset.SpaceMoves(XR_REFERENCE_SPACE_TYPE_STAGE, {}, 0);
		s.Steps(3);
		CHECK(!s.look.recentred && Aside(s) < 0.01f && head_is(s, {0, 0, 0}));
	}
}

// Displays that are turned to their sides: a title draws straight ahead with both eyes, and there it is to be seen.
void TurnedOut(MadeUpCoder& coder) {
	constexpr float TURNED = 0.0873f; // 5 degrees
	Stage           s(coder, {.turned_out = TURNED});
	s.headset.Head(Upright(0.3f, {0, 1.6f, 0}));
	s.Steps(3);
	const auto lenses = s.look.state.lenses.value_or(Lenses {});
	CHECK(Near(lenses.out, std::tan(0.94f + TURNED)) && lenses.in > std::tan(0.70f - TURNED) - 1e-3f && lenses.in < std::tan(0.70f) && lenses.top >= std::tan(0.78f));
	const MadeUpVideo video {.width = 1024, .height = 1024, .eyes = true, .marks = false};
	s.feed.Put(s.Coded(video, 30, s.look.state.head, lenses));
	s.Step();
	for (size_t eye = 0; eye < 2; eye++) {
		const float  turned   = eye == 0 ? TURNED : -TURNED;
		const float  out      = eye == 0 ? 0.94f : 0.70f, in = eye == 0 ? 0.70f : 0.94f; // to the left and to the right
		const double likeness = Near(s.headset.See(eye, 700, 700), [&](float x, float y) -> std::optional<Colour3> {
			const Vector3 look  = Turned(Upright(turned, {}).orientation, {-std::tan(out) + (std::tan(out) + std::tan(in)) * x, std::tan(0.78f) * (1 - 2 * y), -1});
			const float   left  = eye == 0 ? lenses.out : lenses.in;
			const float   u     = (look[0] / -look[2] + left) / (lenses.out + lenses.in);
			const float   v     = (lenses.top - look[1] / -look[2]) / (lenses.top + lenses.bottom);
			return u > 0.01f && u < 0.99f && v > 0.01f && v < 0.99f ? std::optional(MadeUpColour(video, 30, static_cast<int>(eye), u, v)) : std::nullopt;
		});
		std::printf("a display that is turned to its side, eye %zu: %.1f dB\n", eye, likeness);
		CHECK(likeness > 36);
	}
}

void BothEyes(MadeUpCoder& coder) {
	Stage s(coder);
	s.headset.Head(Upright(0.1f, {0, 1.6f, 0}));
	s.Steps(3);
	const auto head = s.look.state.head;
	CHECK(head.has_value());
	// Squeezed at its edges, and drawn for where the head is.
	const MadeUpVideo video {.width = 801, .height = 701, .eyes = true, .columns = 1200, .rows = 1000, .marks = false};
	s.feed.Put(s.Coded(video, 30, head, LENSES));
	s.Step();
	const auto layers = s.headset.Layers();
	CHECK(layers.size() == 1 && layers[0].around && layers[0].width == 1024 && layers[0].height == 1024);
	std::array<Seen, 2> seen;
	for (int eye = 0; eye < 2; eye++) {
		seen[static_cast<size_t>(eye)] = s.headset.See(static_cast<size_t>(eye), 700, 700);
		const double likeness = Near(seen[static_cast<size_t>(eye)], [&](float x, float y) { return std::optional(MadeUpColour(video, 30, eye, x, y)); });
		std::printf("%s eye, spread out by its tables: %.1f dB\n", eye == 0 ? "the left" : "the right", likeness);
		CHECK(likeness > 38);
	}
	CHECK(Alike(seen[0], seen[1]) < 20);

	// The head has gone on turning: the picture stays where it was in the room, and what it does not cover is black.
	s.headset.Head(Upright(-0.1f, {0, 1.6f, 0}));
	s.Step();
	const auto   turned = s.headset.See(0, 700, 700);
	const double still  = Near(turned, [&](float x, float y) -> std::optional<Colour3> {
		const float   left = -LENSES.out, right = LENSES.in, up = LENSES.top, down = -LENSES.bottom;
		const Vector3 look = Turned(Upright(-0.2f, {}).orientation, {left + (right - left) * x, up + (down - up) * y, -1});
		const float   u    = (look[0] / -look[2] - left) / (right - left);
		const float   v    = (up - look[1] / -look[2]) / (up - down);
		return u > 0.01f && u < 0.99f && v > 0.01f && v < 0.99f ? std::optional(MadeUpColour(video, 30, 0, u, v)) : std::nullopt;
	});
	std::printf("after the head has turned by 11 degrees: %.1f dB\n", still);
	CHECK(still > 36 && IsBlack(turned.At(0.99f, 0.5f)));

	// The player recentres: a picture that was drawn before is still seen where it was drawn for.
	s.Until([] { return false; }, 2100000);
	const auto old = s.Coded(video, 30, s.look.state.head, LENSES);
	s.Step();
	const auto right_before = s.headset.See(0, 300, 300);
	(void)right_before;
	s.headset.Recentre();
	s.Step();
	CHECK(s.look.recentred);
	s.feed.Put(old);
	s.Step();
	const double kept = Near(s.headset.See(0, 700, 700), [&](float x, float y) { return std::optional(MadeUpColour(video, 30, 0, x, y)); });
	std::printf("drawn before the player has recentred: %.1f dB\n", kept);
	CHECK(kept > 38);
	s.feed.Put(s.Coded(video, 30, s.look.state.head, LENSES));
	s.Step();
	CHECK(Near(s.headset.See(0, 700, 700), [&](float x, float y) { return std::optional(MadeUpColour(video, 30, 0, x, y)); }) > 38);

	// Evenly spaced, larger than an eye, and without a word about head and lenses: straight ahead of the head.
	const MadeUpVideo even {.width = 1600, .height = 1600, .eyes = true, .marks = false};
	s.feed.Put(s.Coded(even, 31));
	s.Step();
	CHECK(Near(s.headset.See(1, 700, 700), [&](float x, float y) { return std::optional(MadeUpColour(even, 31, 1, x, y)); }) > 38);
	auto unknown         = s.Coded(even, 31);
	unknown.facts.lenses = Lenses {}; // as a title says that was told of none
	s.feed.Put(unknown);
	s.Step();
	CHECK(Near(s.headset.See(1, 700, 700), [&](float x, float y) { return std::optional(MadeUpColour(even, 31, 1, x, y)); }) > 38);
	CHECK(s.screen->Figures().refused == 0);
	auto broken = s.Coded(video, 32);
	broken.tables.resize(10); // the session has checked them, and still
	s.feed.Put(broken);
	s.Step();
	broken = s.Coded(video, 32);
	broken.packets[0].assign(1392, 0xff);
	const auto good = s.headset.See(0, 200, 200);
	s.feed.Put(broken);
	s.Step();
	CHECK(s.screen->Figures().refused == 1 && s.screen->Figures().refused_now == 1 && std::string(s.screen->Figures().refused_why) == "its pieces cannot be read" && s.headset.See(0, 200, 200).rgba == good.rgba);
	s.feed.Put(broken);
	s.Step();
	CHECK(s.screen->Figures().refused_now == 2);
	s.feed.Put(s.Coded(video, 33));
	s.Step();
	CHECK(s.screen->Figures().refused == 2 && s.screen->Figures().refused_now == 0);
	s.feed.Put(broken);
	s.Step();
	s.feed.Put(MadeUpPicture {}); // black is what there is
	s.Step();
	CHECK(s.screen->Figures().refused == 3 && s.screen->Figures().refused_now == 0);
}

// ---- What the report says of colours

std::string ReportOf(MadeUpCoder& coder, const MadeUpHeadset::Wish& wish, int* colours = nullptr, const ScreenWish& shows = {}) {
	const auto folder = std::filesystem::absolute(OwnName("headset-tests-colours"));
	std::filesystem::remove_all(folder);
	std::filesystem::create_directories(folder);
	{
		ReportFile report;
		CHECK(report.Open(folder));
		Stage s(coder, wish, &report);
		s.screen->Set(shows);
		s.Steps(3);
		if (colours != nullptr) {
			*colours = s.headset.Colours();
		}
		CHECK(s.headset.Broken().empty());
		report.Close();
	}
	std::ifstream     in(folder / "report.txt", std::ios::binary);
	const std::string text((std::istreambuf_iterator<char>(in)), {});
	in.close(); // Windows removes no file that is open
	std::filesystem::remove_all(folder);
	return text;
}

void Colours(MadeUpCoder& coder) {
	int  named = 0;
	auto text  = ReportOf(coder, {}, &named);
	const auto says = [&](const char* what) { return text.find(what) != std::string::npos; };
	CHECK(says("HDR: none: the headset's software has no XR_SONY_swapchain_color_space"));
	CHECK(says("the headset's software offers ") && says(" XR_EXT_of_no_use") && says("kinds of images: 37 43 126; used: 43") && !says("colour spaces") && !says("own colours") && named == -1);
	text = ReportOf(coder, {.names_colours = true, .spaces = {0, 2}}, &named);
	CHECK(says("HDR: none: the headset takes no image in BT.2020 with PQ"));
	CHECK(says("kinds of images: 37 43 126 64; used: 43") && says("images of kind 43: 0") && says("images of kind 64: 0 2") && says("the display's own colours: 5") && named == -1);
	// It is told which colours the pictures have only when that is asked for, and only one that asks.
	SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_COLOURS", "709", true);
	text = ReportOf(coder, {.names_colours = true}, &named);
	CHECK(says("KYTYLINK_COLOURS=709: the pictures are said to have BT.709's colours: taken") && named == XR_COLOR_SPACE_REC709_FB);
	text = ReportOf(coder, {}, &named);
	CHECK(!says("KYTYLINK_COLOURS") && named == -1);
	SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_COLOURS");
}

// The picture test: before all else for its time, and then no more. This headset cuts light off at white and shows 8 bits, so its fields are alike and both ramps have steps.
void PictureTest(MadeUpCoder& coder) {
	for (const bool takes: {true, false}) {
		Stage s(coder, {.takes_half = takes});
		s.screen->Set({.picture_test = true});
		s.Steps(4);
		CHECK((s.headset.Layers().size() == 1) == takes && s.headset.Broken().empty());
		if (!takes) {
			continue;
		}
		const auto seen = s.headset.See(0, 400, 400);
		const auto at   = [&](float across, float down) { // of the picture
			const auto place = s.headset.Find(0, {across - 0.5f, 1.65f + (0.5f - down) * 9 / 16, -1});
			return static_cast<int>(seen.At(place[0], place[1])[1]);
		};
		CHECK(at(0.125f, 0.25f) == 255 && at(0.375f, 0.25f) == 255 && at(0.875f, 0.25f) == 255 && at(0.25f, 0.25f) < 60);
		CHECK(at(0.1f, 0.6f) < at(0.9f, 0.6f) && at(0.1f, 0.9f) < at(0.9f, 0.9f) && at(0.9f, 0.9f) < 40);
	}
	// Why there is none, each time the right reason.
	const auto says = [&](const MadeUpHeadset::Wish& wish, const char* what) { return ReportOf(coder, wish, nullptr, {.picture_test = true}).find(what) != std::string::npos; };
	CHECK(says({}, "no picture test: the headset takes no images of kind 97"));
	CHECK(says({.takes_half = true, .draws_no_fine = true}, "no picture test: the graphics card does not draw into images of kind 97"));
	CHECK(says({.most_room = 1100, .takes_half = true}, "no picture test: the headset gave no image for it (XR_RESULT_-3)"));
}

// ---- How fine it is

// A dark ramp of 32 greys that are one of 1023 apart, in upright stripes, in each eye. What the eye sees of each stripe on average, against what the title drew: in steps of 8 bits.
struct Ramp {
	double middle = 0, most = 0; // how far off
	int    apart  = 0;           // greys that differ from the one before
};
constexpr int RAMP = 32, RAMP_FROM = 40, EYE = 1024;
void ShowRamp(Stage& s, uint32_t bits) {
	std::vector<uint16_t> rgb(size_t {2 * EYE} * EYE * 3);
	for (size_t i = 0; i < rgb.size(); i++) {
		rgb[i] = static_cast<uint16_t>(RAMP_FROM + i / 3 % EYE * RAMP / EYE);
	}
	const PictureFacts facts {.coded_width = 2 * EYE, .coded_height = EYE, .eye_width = EYE, .eye_height = EYE, .lenses = LENSES, .bits = bits};
	MadeUpPicture      picture;
	if (bits > USUAL_BITS) {
		CHECK(s.coder.CodeTen(rgb, facts, size_t {2 * EYE} * EYE / 8, picture));
	} else { // as an old host makes it, whose image has 8
		std::vector<uint8_t> rgba(rgb.size() / 3 * 4);
		for (size_t i = 0; i < rgba.size(); i++) {
			rgba[i] = i % 4 == 3 ? 255 : static_cast<uint8_t>(std::lround(rgb[i / 4 * 3 + i % 4] / 1023.0 * 255));
		}
		CHECK(s.coder.Code(rgba, facts, {}, size_t {2 * EYE} * EYE / 8, picture));
	}
	picture.facts.head = s.look.state.head;
	s.feed.Put(picture);
	s.Step();
}
Ramp LookAtRamp(Stage& s) {
	const auto seen = s.headset.See(0, EYE, EYE);
	Ramp       ramp;
	double     before = -1;
	for (int k = 0; k < RAMP; k++) {
		double sum = 0, count = 0;
		for (int y = 100; y < EYE - 100; y++) {
			for (int x = k * EYE / RAMP + 6; x < (k + 1) * EYE / RAMP - 6; x++, count += 3) {
				const auto* p = &seen.rgba[(static_cast<size_t>(y) * EYE + static_cast<size_t>(x)) * 4];
				sum += p[0] + p[1] + p[2];
			}
		}
		const double is = sum / count, off = std::abs(is - (RAMP_FROM + k) / 1023.0 * 255);
		ramp.middle += off / RAMP;
		ramp.most = std::max(ramp.most, off);
		ramp.apart += k > 0 && is > before + 0.1 ? 1 : 0;
		before = is;
	}
	return ramp;
}

void Fine(MadeUpCoder& coder) {
	const auto say = [](const char* what, const Ramp& r) { std::printf("a dark ramp, %s: %.3f of an 8-bit step off in the middle, %.3f at most; %d of %d greys apart\n", what, r.middle, r.most, r.apart, RAMP - 1); };
	Ramp before, fine, switched;
	{
		Stage s(coder);
		s.Steps(3);
		ShowRamp(s, 8);
		before = LookAtRamp(s);
		ShowRamp(s, 10);
		fine = LookAtRamp(s);
	}
	SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_BITS", "8", true); // the way back; and as an older app shows such a picture
	{
		Stage s(coder);
		s.Steps(3);
		ShowRamp(s, 10);
		switched = LookAtRamp(s);
	}
	SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_BITS");
	say("8 bits as before", before);
	say("10 bits, dithered", fine);
	say("10 bits, unpacked with 8", switched);
	CHECK(fine.most < 0.25 && fine.middle < 0.15 && fine.apart >= RAMP - 3); // (the coder has its part in it)
	CHECK(before.most > 0.4 && before.apart < 13 && switched.most > 0.4 && switched.most < 1.5 && switched.apart < 20);
}

constexpr std::array<uint8_t, 12> FIELDS = {255, 255, 255, 128, 128, 128, 255, 0, 0, 0, 0, 0}; // white, grey, red, black, beside each other
void ShowFields(Stage& s, bool eyes) {
	const uint32_t       across = eyes ? 2 * EYE : EYE;
	std::vector<uint8_t> rgba(size_t {across} * EYE * 4);
	for (size_t i = 0; i < rgba.size(); i++) {
		rgba[i] = i % 4 == 3 ? 255 : FIELDS[i / 4 % EYE * 4 / EYE * 3 + i % 4];
	}
	PictureFacts facts {.coded_width = across, .coded_height = EYE};
	(eyes ? facts.eye_width : facts.flat_width)   = EYE;
	(eyes ? facts.eye_height : facts.flat_height) = EYE;
	facts.lenses                                  = eyes ? std::optional(LENSES) : std::nullopt;
	MadeUpPicture picture;
	CHECK(s.coder.Code(rgba, facts, {}, size_t {across} * EYE / 8, picture));
	picture.facts.head = s.look.state.head;
	s.feed.Put(picture);
	s.Steps(2);
}

// Brightness, of a picture that stands still: what is dark gains most, black and white stay, and 0 is the picture as it came, to the bit.
void Brighter(MadeUpCoder& coder) {
	Stage s(coder);
	s.Steps(3);
	const auto show = [&] {
		std::vector<uint8_t> rgba(size_t {2 * EYE} * EYE * 4);
		for (size_t i = 0; i < rgba.size(); i++) { // four greys, 0, 26, 128 and 255
			rgba[i] = i % 4 == 3 ? 255 : std::array<uint8_t, 4> {0, 26, 128, 255}[i / 4 % EYE * 4 / EYE];
		}
		MadeUpPicture picture;
		CHECK(s.coder.Code(rgba, {.coded_width = 2 * EYE, .coded_height = EYE, .eye_width = EYE, .eye_height = EYE, .lenses = LENSES}, {}, size_t {2 * EYE} * EYE / 8, picture));
		picture.facts.head = s.look.state.head;
		s.feed.Put(picture);
		s.Step();
	};
	const auto seen = [&](int steps) {
		s.screen->Set({.brightness = steps});
		s.Steps(2);
		const auto            all = s.headset.See(0, EYE, EYE);
		std::array<double, 4> grey {};
		for (size_t k = 0; k < 4; k++) {
			for (size_t i = 0; i < 100 * 100; i++) {
				grey[k] += all.rgba[((400 + i / 100) * EYE + k * EYE / 4 + 70 + i % 100) * 4 + 1] / 10000.0;
			}
		}
		std::printf("Brightness %+d: 0, 26, 128 and 255 are seen as %.1f, %.1f, %.1f and %.1f\n", steps, grey[0], grey[1], grey[2], grey[3]);
		return grey;
	};
	show();
	const auto as_it_is = s.headset.See(0, 300, 300).rgba;
	const auto none = seen(0), more = seen(5), less = seen(-5);
	CHECK(std::abs(none[1] - 26) < 1 && std::abs(none[2] - 128) < 1);
	CHECK(more[0] < 0.6 && more[3] > 254.4 && std::abs(more[1] - 255 * std::pow(26 / 255.0, std::exp2(-0.5))) < 1 && std::abs(more[2] - 255 * std::pow(128 / 255.0, std::exp2(-0.5))) < 1);
	CHECK(less[0] < 0.6 && less[3] > 254.4 && less[1] < 12 && less[2] < 98);
	(void)seen(0);
	CHECK(s.headset.See(0, 300, 300).rgba == as_it_is);
	ShowFields(s, false); // a flat picture is not touched by it
	const auto flat = s.headset.See(0, 300, 300).rgba;
	s.screen->Set({.brightness = 5});
	s.Steps(2);
	CHECK(s.headset.See(0, 300, 300).rgba == flat);
}

// ---- HDR, by a headset's software that has it. (None that has it is known: this one is made up.)

void ShowPq(Stage& s) { // flat, of 0, 100, 1000 and 4000 nits
	std::vector<uint16_t> rgb(size_t {EYE} * EYE * 3);
	for (size_t i = 0; i < rgb.size(); i++) {
		rgb[i] = std::array<uint16_t, 4> {0, 520, 769, 923}[i / 3 % EYE * 4 / EYE];
	}
	MadeUpPicture picture;
	CHECK(s.coder.CodeTen(rgb, {.colour = Colour::Hdr10, .coded_width = EYE, .coded_height = EYE, .flat_width = EYE, .flat_height = EYE}, size_t {EYE} * EYE / 4, picture));
	s.feed.Put(picture);
	s.Steps(2);
}

void Hdr(MadeUpCoder& coder) {
	const std::vector<int> PQ    = {XR_COLOR_SPACE_SRGB_NONLINEAR_SONY, XR_COLOR_SPACE_BT2020_PQ_SONY};
	const auto             about = [](float is, float want, float off = 0.02f) { return std::abs(is - want) <= want * off + 0.02f; };
	const auto             seen  = [](Stage& s) { return s.headset.See(0, 400, 400); };
	Seen                   plain;
	{
		Stage s(coder);
		s.Steps(3);
		ShowFields(s, true);
		plain = seen(s);
		CHECK(!s.headset.Nits(0, 0.1f, 0.5f) && !s.screen->Can().hdr && !s.screen->Figures().hdr && !s.screen->Figures().hdr_refused);
	}
	{ // It offers it: what the title drew is seen the same, now with its nits; brighter by the player's steps, and never above what they say.
		Stage s(coder, {.spaces = PQ});
		s.Steps(3);
		CHECK(s.screen->Can().hdr && !s.screen->Can().light);
		ShowFields(s, true);
		const auto white = s.headset.Nits(0, 0.125f, 0.5f), grey = s.headset.Nits(1, 0.375f, 0.5f), red = s.headset.Nits(0, 0.625f, 0.5f), black = s.headset.Nits(0, 0.875f, 0.5f);
		CHECK(white && about((*white)[0], 265) && about((*white)[2], 265) && about((*grey)[1], 265 * 0.2158f) && (*black)[1] < 0.1f);
		CHECK(about((*red)[0], 265 * 0.6274f) && about((*red)[1], 265 * 0.0691f, 0.05f) && about(s.headset.ToldNits(), 265) && !s.screen->Figures().hdr); // (its picture is no HDR)
		std::printf("a VR title in HDR: white %.1f nits, grey %.1f; as without HDR by %.1f dB\n", (*white)[0], (*grey)[1], Alike(seen(s), plain));
		CHECK(Alike(seen(s), plain) > 45);
		s.screen->Set({.brightness = 5});
		s.Steps(2);
		CHECK(about((*s.headset.Nits(0, 0.125f, 0.5f))[0], 530) && about(s.headset.ToldNits(), 530));
		s.screen->Set({.brightness = 0});
		ShowFields(s, false);
		CHECK(about((*s.headset.Nits(0, 0.125f, 0.5f))[0], 203)); // an SDR picture on its plane
		CHECK(about(s.headset.ToldNits(), 203) && !s.screen->Figures().hdr);
		ShowPq(s);
		CHECK(s.headset.ToldNits() == 0 && s.screen->Figures().hdr); // how bright this one goes nobody has said, and not what was said of the one before
		s.screen->Set({.title_light = ScreenLight {1500 * 10000, 400 * 10000, 50}});
		ShowPq(s);
		CHECK(about(s.headset.ToldNits(), 1500));
		s.screen->Set({});
		ShowPq(s);
		CHECK(s.headset.ToldNits() == 0);
		CHECK(about((*s.headset.Nits(0, 0.375f, 0.5f))[1], 100) && about((*s.headset.Nits(0, 0.625f, 0.5f))[1], 1000) && about((*s.headset.Nits(0, 0.875f, 0.5f))[1], 4000)); // as it came
		// The player does not want it, then does.
		ShowFields(s, true);
		s.screen->Set({.hdr = false});
		s.Steps(3);
		CHECK(!s.headset.Nits(0, 0.125f, 0.5f) && seen(s).rgba == plain.rgba && !s.screen->Figures().hdr);
		s.screen->Set({});
		s.Steps(3);
		CHECK(s.headset.Nits(0, 0.125f, 0.5f).has_value() && !s.screen->Figures().hdr_refused && s.headset.Broken().empty());
	}
	{ // One that has it for images of half floats alone. They are fine enough: nothing is dithered, so a picture drawn anew is the same to the bit.
		Stage s(coder, {.spaces = PQ, .spaces_of_half = true});
		s.Steps(3);
		ShowFields(s, true);
		const auto white = s.headset.Nits(0, 0.125f, 0.5f), red = s.headset.Nits(0, 0.625f, 0.5f);
		CHECK(s.screen->Can().hdr && white && red && about((*white)[0], 265) && about((*red)[0], 265 * 0.6274f) && Alike(seen(s), plain) > 45);
		const auto once = s.headset.Nits(0, 0.4f, 0.5f);
		s.screen->Set({.brightness = 5});
		s.Steps(2);
		s.screen->Set({});
		s.Steps(2);
		CHECK(once && s.headset.Nits(0, 0.4f, 0.5f) == once);
		ShowPq(s);
		CHECK(about((*s.headset.Nits(0, 0.625f, 0.5f))[1], 1000) && s.screen->Figures().hdr);
	}
	{ // An error that may pass: without for a second, and then again.
		Stage s(coder, {.spaces = PQ});
		s.Steps(3);
		s.headset.FailSpaces(1);
		const uint64_t failed = NowUs();
		ShowFields(s, true);
		CHECK(!s.headset.Nits(0, 0.125f, 0.5f) && seen(s).rgba == plain.rgba && s.screen->Can().hdr && !s.screen->Figures().hdr_refused);
		uint32_t     tries = 0;
		const auto   again = [&] { // a picture each tenth of a second
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			ShowFields(s, true);
			tries++;
			return s.headset.Nits(0, 0.125f, 0.5f).has_value();
		};
		const bool late = NowUs() - failed > SECOND_US * 8 / 10; // where a picture takes a second itself, the first try may be the one that has it again
		while (!again() && tries < 50) {
		}
		CHECK((tries > 1 || late) && s.headset.Nits(0, 0.125f, 0.5f).has_value() && !s.screen->Figures().hdr_refused);
		// It does not pass: three times, and no more in this session.
		s.screen->Set({.hdr = false});
		ShowFields(s, true);
		s.headset.FailSpaces(1000);
		s.screen->Set({});
		tries                = 0;
		const uint64_t since = NowUs();
		while (!s.screen->Figures().hdr_refused && tries < 100) {
			CHECK(!again());
		}
		CHECK(s.screen->Figures().hdr_refused && !s.screen->Can().hdr && NowUs() - since > 3 * SECOND_US / 2);
		s.headset.FailSpaces(0);
		for (int i = 0; i < 12; i++) {
			CHECK(!again());
		}
	}
	{ // The graphics card does not draw into such images: that is not the headset's doing.
		Stage s(coder, {.spaces = PQ, .draws_no_fine = true});
		s.Steps(3);
		ShowFields(s, true);
		CHECK(!s.headset.Nits(0, 0.125f, 0.5f) && seen(s).rgba == plain.rgba && !s.screen->Can().hdr && !s.screen->Figures().hdr_refused && s.screen->Figures().refused == 0);
	}
	{ // It has no planes for a picture in HDR: none is asked for. A VR title's eyes need none.
		Stage s(coder, {.spaces = PQ, .no_fine_planes = true});
		s.Steps(3);
		ShowFields(s, true);
		CHECK(s.headset.Nits(0, 0.125f, 0.5f).has_value() && !s.screen->Can().hdr && !s.screen->Can().fine && !s.screen->Figures().hdr_refused);
	}
	{ // It refuses halfway: the same picture as without, at once, and it is said.
		Stage s(coder, {.spaces = PQ, .refuses_spaces = true});
		s.Steps(3);
		CHECK(s.screen->Can().hdr);
		ShowFields(s, true);
		CHECK(!s.headset.Nits(0, 0.125f, 0.5f) && seen(s).rgba == plain.rgba && !s.screen->Can().hdr && s.screen->Figures().hdr_refused && !s.screen->Figures().hdr && s.screen->Figures().refused == 0);
		s.Steps(5);
		CHECK(s.headset.Broken().empty());
	}
	{ // It loses it in the middle: its software ends, and comes back without. A flat title's PQ that still comes is made SDR here. Then it has it again.
		Stage s(coder, {.spaces = PQ});
		s.Steps(3);
		ShowFields(s, true);
		CHECK(s.headset.Nits(0, 0.125f, 0.5f).has_value());
		for (const auto& spaces: {std::vector<int> {}, PQ}) {
			const uint32_t sessions = s.headset.Sessions();
			s.headset.Offers(spaces);
			s.headset.Lose();
			s.Step();
			CHECK(s.Until([&] { return s.headset.Sessions() == sessions + 1 && s.headset.Layers().size() == 1; }, 4 * SECOND_US));
			s.Steps(2);
			CHECK(s.headset.Nits(0, 0.125f, 0.5f).has_value() == !spaces.empty() && s.screen->Can().hdr == !spaces.empty() && !s.screen->Figures().hdr && !s.screen->Figures().hdr_refused);
			CHECK(Alike(seen(s), plain) > 45);
			if (spaces.empty()) {
				ShowPq(s);
				const auto flat = s.headset.See(0, 400, 400);
				const auto        at   = [&](float across) { return s.headset.Find(0, {(across - 0.5f) * 3.2f, 1.65f, -2.5f})[0]; }; // (it hangs there, 3.2 m wide)
				const auto* const dark = flat.At(at(0.375f), 0.5f);
				const auto* const top  = flat.At(at(0.625f), 0.5f);
				std::printf("PQ that still comes when HDR is lost: 100 and 1000 nits are seen as %d and %d\n", dark[1], top[1]);
				CHECK(!s.headset.Nits(0, 0.375f, 0.5f) && dark[1] > 150 && dark[1] < 220 && top[1] > 240);
				ShowFields(s, true);
			}
		}
		CHECK(s.headset.Broken().empty());
	}
	const auto says = [&](const MadeUpHeadset::Wish& wish, const char* what) { return ReportOf(coder, wish).find(what) != std::string::npos; };
	CHECK(says({.spaces = PQ, .refuses_spaces = true}, "HDR: the headset takes images of kind 64 in BT.2020 with PQ"));
	CHECK(says({.spaces = PQ, .spaces_of_half = true}, "HDR: the headset takes images of kind 97 in BT.2020 with PQ"));
	CHECK(says({.spaces = PQ, .draws_no_fine = true}, "HDR: the headset offers it, but the graphics card does not draw into such images"));
	CHECK(says({.spaces = PQ, .no_fine_planes = true}, "HDR: the graphics card cannot unpack pictures in HDR"));
}

// ---- A flat picture has the light that the window gives it

double SrgbOf(double light) {
	return 255 * (light <= 0.0031308 ? light * 12.92 : 1.055 * std::pow(light, 1 / 2.4) - 0.055);
}
double PqNumber(double nits) {
	const double p = std::pow(nits / 10000, 0.1593017578125);
	return std::pow((0.8359375 + 18.8515625 * p) / (1 + 18.6875 * p), 78.84375);
}

// Eight fields beside each other. With `ten` they are numbers of 10 bits, in PQ.
constexpr size_t FLAT_FIELDS = 8;
using Fields                 = std::array<std::array<uint16_t, 3>, FLAT_FIELDS>;
MadeUpPicture CodedFields(MadeUpCoder& coder, const Fields& fields, bool ten) {
	const PictureFacts    facts {.colour = ten ? Colour::Hdr10 : Colour::Sdr709, .coded_width = EYE, .coded_height = EYE, .flat_width = EYE, .flat_height = EYE};
	std::vector<uint16_t> rgb(size_t {EYE} * EYE * 3);
	std::vector<uint8_t>  rgba(size_t {EYE} * EYE * 4, 255);
	for (size_t i = 0; i < size_t {EYE} * EYE; i++) {
		for (size_t k = 0; k < 3; k++) {
			const uint16_t number = fields[i % EYE * FLAT_FIELDS / EYE][k];
			rgb[i * 3 + k]        = number;
			rgba[i * 4 + k]       = static_cast<uint8_t>(number);
		}
	}
	MadeUpPicture picture;
	CHECK(ten ? coder.CodeTen(rgb, facts, size_t {EYE} * EYE / 4, picture) : coder.Code(rgba, facts, {}, size_t {EYE} * EYE / 4, picture));
	return picture;
}
using Shares = std::array<std::array<double, 3>, FLAT_FIELDS>; // of each field's middle, 0 to 255
Shares InTheWindow(const MadeUpPicture& picture) {
	MadeUpFeed   feed;
	Error        error;
	const auto   screen = MakeScreen({.memory_width = EYE, .memory_height = EYE, .memory_rate = 0, .copies = true});
	Shares       is {};
	CHECK(screen->Begin(nullptr, feed, error));
	feed.Put(picture);
	std::vector<uint8_t> rgba;
	uint32_t             width = 0, height = 0;
	CHECK(screen->Draw(true, nullptr, error) && screen->Draw(true, nullptr, error) && screen->Pixels(rgba, width, height) && width == EYE && height == EYE);
	for (size_t i = 0; i < FLAT_FIELDS * 60 * 100 * 3 && rgba.size() == size_t {EYE} * EYE * 4; i++) {
		const size_t field = i / (60 * 100 * 3), x = field * EYE / FLAT_FIELDS + 34 + i / 3 % 60, y = 460 + i / 180 % 100;
		is[field][i % 3] += rgba[(y * EYE + x) * 4 + i % 3] / 6000.0;
	}
	screen->End();
	return is;
}
Shares InTheRoom(Stage& s) {
	const auto seen = s.headset.See(0, EYE, EYE);
	Shares     is {};
	for (size_t field = 0; field < FLAT_FIELDS; field++) { // (it hangs there, 3.2 m wide)
		const float at = s.headset.Find(0, {((static_cast<float>(field) + 0.5f) / FLAT_FIELDS - 0.5f) * 3.2f, 1.65f, -2.5f})[0] * EYE;
		for (size_t i = 0; i < 20 * 100 * 3; i++) {
			is[field][i % 3] += seen.rgba[((EYE / 2 - 50 + i / 60) * EYE + static_cast<size_t>(at) - 10 + i / 3 % 20) * 4 + i % 3] / 2000.0;
		}
	}
	return is;
}
// The farthest that the eye in the headset is from the window on a screen of gamma 2.2, in steps of sRGB's 8 bits.
double AsTheWindow(Stage& s, const MadeUpPicture& picture, const Shares& window, const char* what) {
	s.feed.Put(picture);
	s.Steps(2);
	const Shares room = InTheRoom(s);
	double       most = 0;
	for (size_t i = 0; i < FLAT_FIELDS; i++) {
		std::array<double, 3> want {};
		for (size_t k = 0; k < 3; k++) {
			want[k] = SrgbOf(std::pow(window[i][k] / 255, 2.2));
			most    = std::max(most, std::abs(want[k] - room[i][k]));
		}
		std::printf("%s, field %zu: the window has (%.0f %.0f %.0f), on a screen of gamma 2.2 as light as (%.1f %.1f %.1f); in the headset (%.1f %.1f %.1f)\n", what, i, window[i][0], window[i][1], window[i][2], want[0],
		            want[1], want[2], room[i][0], room[i][1], room[i][2]);
	}
	return most;
}

Fields PqFields() { // 1, 5, 20, 100, 203, 1000 and 4000 nits, and an orange of 300
	Fields fields {};
	size_t i = 0;
	for (const double nits: {1.0, 5.0, 20.0, 100.0, 203.0, 1000.0, 4000.0}) {
		fields[i++].fill(static_cast<uint16_t>(std::lround(PqNumber(nits) * 1023)));
	}
	fields[i] = {static_cast<uint16_t>(std::lround(PqNumber(300) * 1023)), static_cast<uint16_t>(std::lround(PqNumber(120) * 1023)), static_cast<uint16_t>(std::lround(PqNumber(30) * 1023))};
	return fields;
}

// The number that the emulator makes of so many nits of grey for an app without HDR, by its formulas (gpu_video_out_hdr10_to_sdr.inc) with white at 203.
double SdrNumber(double nits, ToneMapping tone) {
	constexpr double WHITE    = 203;
	const auto       shoulder = [](double x, double knee, double most) {
        const double span = 1 - knee, over = (x - knee) / span, white = (most - knee) / span;
        return x <= knee ? x : knee + span * over * (1 + over / (white * white)) / (1 + over);
	};
	const auto back = [](double pq) {
		const double p = std::pow(pq, 1 / 78.84375);
		return 10000 * std::pow(std::max(p - 0.8359375, 0.0) / (18.8515625 - 18.6875 * p), 1 / 0.1593017578125);
	};
	double x = nits / WHITE;
	if (tone == ToneMapping::Natural) {
		x = shoulder(x, 0.75, 10000 / WHITE);
	} else if (tone == ToneMapping::Contrast) {
		x = shoulder(0.18 * std::pow(x / 0.18, 1.1), 0.9, 0.18 * std::pow(10000 / WHITE / 0.18, 1.1));
	} else {
		const double top = PqNumber(4000), most = PqNumber(WHITE) / top, knee = 1.5 * most - 0.5, e = std::min(PqNumber(nits) / top, 1.0);
		if (e > knee) {
			const double t = (e - knee) / (1 - knee), t2 = t * t, t3 = t2 * t;
			x = back(((2 * t3 - 3 * t2 + 1) * knee + (t3 - 2 * t2 + t) * (1 - knee) + (-2 * t3 + 3 * t2) * most) * top) / WHITE;
		}
	}
	return 255 * std::pow(std::clamp(x, 0.0, 1.0), 1 / 2.2);
}

void FlatLight(MadeUpCoder& coder) {
	{ // The host has made SDR of an HDR title's picture, in each of its ways.
		constexpr std::array<std::pair<ToneMapping, const char*>, 3> TONES = {{{ToneMapping::Natural, "Natural"}, {ToneMapping::Highlights, "Highlights"}, {ToneMapping::Contrast, "Contrast"}}};
		std::array<MadeUpPicture, 3> pictures;
		std::array<Shares, 3>        windows {};
		for (size_t i = 0; i < TONES.size(); i++) {
			Fields fields {};
			size_t field = 0;
			for (const double nits: {1.0, 3.0, 10.0, 40.0, 100.0, 203.0, 800.0, 4000.0}) {
				fields[field++].fill(static_cast<uint16_t>(std::lround(SdrNumber(nits, TONES[i].first))));
			}
			pictures[i] = CodedFields(coder, fields, false);
			windows[i]  = InTheWindow(pictures[i]);
		}
		Stage s(coder);
		s.headset.Head({{0, 0, 0, 1}, {0, 1.65f, 0}});
		s.Steps(3);
		CHECK(AsTheWindow(s, pictures[0], windows[0], "Natural, read as sRGB") > 5); // (as it was)
		s.screen->Set({.panel = true});
		for (size_t i = 0; i < TONES.size(); i++) {
			CHECK(AsTheWindow(s, pictures[i], windows[i], TONES[i].second) < 1.5);
		}
	}
	const auto pq     = CodedFields(coder, PqFields(), true);
	const auto window = InTheWindow(pq); // (before there is a headset: each of them has its own Vulkan)
	Stage      s(coder);
	s.headset.Head({{0, 0, 0, 1}, {0, 1.65f, 0}});
	s.Steps(3);
	const double most = AsTheWindow(s, pq, window, "HDR made SDR here");
	CHECK(most < 2);
	// Brightness: another white, for this picture as it stands.
	const auto usual = InTheRoom(s);
	s.screen->Set({.sdr_white = 100});
	s.Steps(2);
	const auto brighter = InTheRoom(s);
	CHECK(brighter[2][1] > usual[2][1] + 20 && brighter[3][1] > usual[3][1] + 20 && brighter[6][1] >= usual[6][1] - 1);
	s.screen->Set({.brightness = 5}); // (that is the eyes')
	s.Steps(2);
	CHECK(std::abs(InTheRoom(s)[2][1] - usual[2][1]) < 0.5);
}

// The eyes by the PS VR2's panel. Beside each other: a dark grey, a middle one, BT.709's red and skin as a title writes them for that panel, by the standard matrix from BT.709 to P3 (D65).
void Panel(MadeUpCoder& coder) {
	using Three               = std::array<double, 3>;
	const auto     of_panel   = [](Three light) { // as the title does it: light of BT.709 into P3, and gamma 2.2
        const Three p3 {0.822462 * light[0] + 0.177538 * light[1], 0.033194 * light[0] + 0.966806 * light[1], 0.017083 * light[0] + 0.072398 * light[1] + 0.910519 * light[2]};
        return Three {std::pow(p3[0], 1 / 2.2), std::pow(p3[1], 1 / 2.2), std::pow(p3[2], 1 / 2.2)};
	};
	const auto     srgb  = [](double light) { return 255 * (light <= 0.0031308 ? light * 12.92 : 1.055 * std::pow(light, 1 / 2.4) - 0.055); };
	constexpr auto LIGHT = std::array {Three {0.004, 0.004, 0.004}, Three {0.2, 0.2, 0.2}, Three {0.6, 0, 0}, Three {0.5, 0.25, 0.15}};
	const auto     show  = [&](Stage& s, bool eyes) {
		const uint32_t       across = eyes ? 2 * EYE : EYE;
		std::vector<uint8_t> rgba(size_t {across} * EYE * 4);
		for (size_t i = 0; i < rgba.size(); i++) {
			rgba[i] = i % 4 == 3 ? 255 : static_cast<uint8_t>(std::lround(255 * of_panel(LIGHT[i / 4 % EYE * 4 / EYE])[i % 4]));
		}
		PictureFacts facts {.coded_width = across, .coded_height = EYE};
		(eyes ? facts.eye_width : facts.flat_width)   = EYE;
		(eyes ? facts.eye_height : facts.flat_height) = EYE;
		facts.lenses                                  = eyes ? std::optional(LENSES) : std::nullopt;
		MadeUpPicture picture;
		CHECK(s.coder.Code(rgba, facts, {}, size_t {across} * EYE / 8, picture));
		picture.facts.head = s.look.state.head;
		s.feed.Put(picture);
		s.Steps(2);
	};
	const auto off = [&](Stage& s, const char* what) { // the farthest from what the title meant, in steps of 8 bits
		const auto all  = s.headset.See(0, EYE, EYE);
		double     most = 0;
		for (size_t k = 0; k < LIGHT.size(); k++) {
			Three mean {};
			for (size_t i = 0; i < 100 * 100 * 3; i++) {
				mean[i % 3] += all.rgba[((400 + i / 300) * EYE + k * EYE / 4 + 70 + i / 3 % 100) * 4 + i % 3] / 10000.0;
			}
			std::printf("%s: meant (%.0f %.0f %.0f), seen (%.1f %.1f %.1f)\n", what, srgb(LIGHT[k][0]), srgb(LIGHT[k][1]), srgb(LIGHT[k][2]), mean[0], mean[1], mean[2]);
			for (size_t c = 0; c < 3; c++) {
				most = std::max(most, std::abs(mean[c] - srgb(LIGHT[k][c])));
			}
		}
		return most;
	};
	{
		Stage s(coder);
		s.Steps(3);
		show(s, true);
		CHECK(off(s, "as sRGB") > 10);
		const auto before = s.headset.See(0, 400, 400).rgba;
		for (const bool is: {true, false}) { // while the title's picture stands still
			s.screen->Set({.panel = is});
			s.Steps(2);
			CHECK(is ? off(s, "as the panel's") < 3 : s.headset.See(0, 400, 400).rgba == before);
		}
	}
	{ // In HDR no colour is lost: P3's own red has no place in BT.709.
		Stage s(coder, {.spaces = {XR_COLOR_SPACE_SRGB_NONLINEAR_SONY, XR_COLOR_SPACE_BT2020_PQ_SONY}});
		s.screen->Set({.panel = true});
		s.Steps(3);
		ShowFields(s, true);
		const auto white = s.headset.Nits(0, 0.125f, 0.5f), red = s.headset.Nits(0, 0.625f, 0.5f);
		CHECK(white && red && std::abs((*white)[0] - 265) < 6 && std::abs((*red)[0] - 265 * 0.7538f) < 5 && std::abs((*red)[1] - 265 * 0.0457f) < 2);
		ShowFields(s, false); // a flat one has a TV's colours, and the same gamma
		const auto flat_white = s.headset.Nits(0, 0.125f, 0.5f), flat_red = s.headset.Nits(0, 0.625f, 0.5f), flat_grey = s.headset.Nits(0, 0.375f, 0.5f);
		CHECK(flat_white && flat_red && flat_grey && std::abs((*flat_white)[0] - 203) < 5 && std::abs((*flat_red)[0] - 203 * 0.6274f) < 4 && std::abs((*flat_grey)[1] - 203 * 0.2195f) < 2);
	}
}

// ---- How sharp it is

// Small letters all over an eye, by the place in it from 0 to 1: light. `size`: the display's pixels across, and a letter is ten of them high.
float Letters(float x, float y, float size) {
	static constexpr std::array<std::array<uint8_t, 7>, 8> SHAPES = {{{17, 18, 20, 24, 20, 18, 17}, {17, 17, 10, 4, 4, 4, 4}, {31, 4, 4, 4, 4, 4, 4}, {16, 16, 16, 16, 16, 16, 31},
	                                                                   {14, 4, 4, 4, 4, 4, 14}, {17, 25, 25, 21, 19, 19, 17}, {14, 17, 1, 6, 8, 16, 31}, {14, 17, 17, 14, 17, 17, 14}}};
	const float unit   = 10.0f / 7 / size;
	const auto  column = static_cast<uint32_t>(x / unit), row = static_cast<uint32_t>(y / unit);
	const auto  letter = column / 6 * 31 + row / 10 * 17;
	const auto  across = column % 6, down = row % 10;
	const bool  ink    = across < 5 && down < 7 && letter % 7 != 0 && (SHAPES[letter % 8][down] >> (4 - across) & 1u) != 0;
	return ink ? (row / 10 % 3 == 0 ? 0.35f : 0.8f) : 0.01f;
}

float ToNumber(float light) {
	return light <= 0.0031308f ? light * 12.92f : 1.055f * std::pow(light, 1 / 2.4f) - 0.055f;
}

// The mean of the light in a pixel, as the screen's number.
template <typename Place>
float Pixel(uint32_t x, uint32_t y, uint32_t width, uint32_t height, float size, const Place& place) {
	constexpr int TIMES = 6;
	float         sum   = 0;
	for (int i = 0; i < TIMES * TIMES; i++) {
		sum += Letters(place((static_cast<float>(x) + (static_cast<float>(i % TIMES) + 0.5f) / TIMES) / static_cast<float>(width)),
		               place((static_cast<float>(y) + (static_cast<float>(i / TIMES) + 0.5f) / TIMES) / static_cast<float>(height)), size);
	}
	return ToNumber(sum / (TIMES * TIMES));
}

// An eye that is squeezed like the one that was measured of a real title: 2.1 of its pixels for each even one in the middle and 0.4 at the edges.
float TitleSqueezes(float at) {
	constexpr float TURN = 6.2831853f;
	return at - 0.845f * std::sin(TURN * at) / TURN + 0.255f * std::sin(2 * TURN * at) / (2 * TURN);
}

struct Sharpness {
	double   middle = 0; // dB, of a third of the view each way
	double   bands  = 0; // above and below that, and beside it: the title drew these fine one way and coarse the other
	double   all    = 0;
	uint32_t width  = 0; // of the eye's image
	Seen     seen;
};

struct FinePicture {
	uint32_t           eye, headset, display; // pixels across: of the title's eye, what the headset asks for, what it has
	MadeUpPicture      coded;
	std::vector<float> ideal; // of the display's pixels

	FinePicture(MadeUpCoder& coder, uint32_t eye_pixels, uint32_t headset_pixels, uint32_t display_pixels): eye(eye_pixels), headset(headset_pixels), display(display_pixels) {
		const auto         size = static_cast<float>(display);
		std::vector<float> even(size_t {eye} * 16 + 1); // the other way round, of which there is no formula
		size_t             low = 0;
		for (size_t i = 0; i < even.size(); i++) {
			constexpr size_t FINE = 200000;
			const float      at   = static_cast<float>(i) / static_cast<float>(even.size() - 1);
			while (low < FINE && TitleSqueezes(static_cast<float>(low) / FINE) < at) {
				low++;
			}
			even[i] = static_cast<float>(low) / FINE;
		}
		const auto           title = [&](float at) { return even[static_cast<size_t>(at * static_cast<float>(even.size() - 1) + 0.5f)]; };
		std::vector<uint8_t> rgba(size_t {eye} * 2 * eye * 4, 255);
		for (uint32_t y = 0; y < eye; y++) {
			for (uint32_t x = 0; x < eye; x++) {
				const auto number = static_cast<uint8_t>(std::lround(255 * Pixel(x, y, eye, eye, size, title)));
				for (const uint32_t at: {x, x + eye}) {
					std::fill_n(&rgba[(size_t {y} * eye * 2 + at) * 4], 3, number);
				}
			}
		}
		std::vector<uint16_t> tables;
		for (int i = 0; i < 4; i++) {
			for (uint32_t k = 0; k < eye; k++) {
				tables.push_back(static_cast<uint16_t>(std::lround(TitleSqueezes((static_cast<float>(k) + 0.5f) / static_cast<float>(eye)) * 65535)));
			}
		}
		PictureFacts facts;
		facts.eye_width = facts.eye_height = facts.coded_height = facts.columns = facts.rows = eye;
		facts.coded_width                                                                      = eye * 2;
		facts.lenses                                                                           = LENSES;
		CHECK(coder.Code(rgba, facts, tables, MUCH, coded));
		ideal.reserve(size_t {display} * display);
		for (uint32_t y = 0; y < display; y++) {
			for (uint32_t x = 0; x < display; x++) {
				ideal.push_back(Pixel(x, y, display, display, size, [](float at) { return at; }));
			}
		}
	}

	// As the player sees it with this wish for the eyes, the headset having `says` Hz to draw it.
	Sharpness See(MadeUpCoder& coder, const char* wish, uint32_t says, int pictures) const {
		SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_EYES", wish, true);
		Stage s(coder, {.eye_width = headset, .eye_height = headset, .says = says});
		SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_EYES");
		s.Steps(3);
		for (int i = 0; i < pictures; i++) {
			auto next       = coded;
			next.facts.head = s.look.state.head;
			next.facts.headset_state = s.look.state.number;
			s.feed.Put(next);
			s.Step();
		}
		Sharpness out;
		const auto layers = s.headset.Layers();
		CHECK(layers.size() == 1 && layers[0].around);
		out.width = layers.empty() ? 0 : layers[0].width;
		out.seen  = s.headset.See(0, display, display);
		double sum = 0, sum_middle = 0, count_middle = 0, sum_bands = 0, count_bands = 0, sum_corners = 0, count_corners = 0;
		for (uint32_t y = 0; y < display; y++) {
			for (uint32_t x = 0; x < display; x++) {
				const size_t at  = size_t {y} * display + x;
				const double off = out.seen.rgba[at * 4 + 1] - 255.0 * static_cast<double>(ideal[at]);
				sum += off * off;
				const bool across = x > display / 3 && x < display * 2 / 3, down = y > display / 3 && y < display * 2 / 3;
				(across && down ? sum_middle : across || down ? sum_bands : sum_corners) += off * off;
				(across && down ? count_middle : across || down ? count_bands : count_corners)++;
			}
		}
		out.all    = Decibels(sum, static_cast<double>(ideal.size()));
		out.middle = Decibels(sum_middle, count_middle);
		out.bands  = Decibels(sum_bands, count_bands);
		std::printf("small letters, eyes \"%s\", drawn at %u: %.2f dB in the middle, %.2f in the bands around it, %.2f in the corners, %.2f all over; drawn in %u us\n", wish, out.width, out.middle, out.bands,
		            Decibels(sum_corners, count_corners), out.all, s.screen->Figures().draw_us);
		return out;
	}
};

// Lines as thin as the title can draw them, where its eye is fine across them and coarse along them: each has to come through with the light that it has, wherever it falls between two pixels here. Else it
// flickers when the head moves.
void ThinLines(MadeUpCoder& coder) {
	constexpr uint32_t EYE = 816, HEADSET = 688, APART = 13;
	constexpr uint8_t  GROUND = 64, LINE = 128; // (nothing is cut off at black or white)
	const auto finer = [](float at) { return (TitleSqueezes(at + 0.001f) - TitleSqueezes(at - 0.001f)) / 0.002f; };
	for (const bool upright: {true, false}) {
		std::vector<uint8_t> rgba(size_t {EYE} * 2 * EYE * 4, 255);
		for (uint32_t y = 0; y < EYE; y++) {
			for (uint32_t x = 0; x < EYE * 2; x++) {
				std::fill_n(&rgba[(size_t {y} * EYE * 2 + x) * 4], 3, (upright ? x % EYE : y) % APART == 0 ? LINE : GROUND);
			}
		}
		std::vector<uint16_t> tables;
		for (int i = 0; i < 4; i++) {
			for (uint32_t k = 0; k < EYE; k++) {
				tables.push_back(static_cast<uint16_t>(std::lround(TitleSqueezes((static_cast<float>(k) + 0.5f) / EYE) * 65535)));
			}
		}
		PictureFacts facts;
		facts.eye_width = facts.eye_height = facts.coded_height = facts.columns = facts.rows = EYE;
		facts.coded_width                                                                      = EYE * 2;
		facts.lenses                                                                           = LENSES;
		MadeUpPicture coded;
		CHECK(coder.Code(rgba, facts, tables, MUCH, coded));
		SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_EYES", "100", true);
		Stage s(coder, {.eye_width = HEADSET, .eye_height = HEADSET, .says = 2});
		SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_EYES");
		s.Steps(3);
		for (int i = 0; i < 3; i++) {
			coded.facts.head          = s.look.state.head;
			coded.facts.headset_state = s.look.state.number;
			s.feed.Put(coded);
			s.Step();
		}
		const auto seen  = s.headset.See(0, HEADSET, HEADSET);
		float      least = 100, most = -100;
		float      at    = 0.4f;
		for (uint32_t line = APART; line < EYE; line += APART) {
			const float there = (static_cast<float>(line) + 0.5f) / EYE;
			if (there < TitleSqueezes(0.4f) || there > TitleSqueezes(0.6f)) {
				continue;
			}
			while (TitleSqueezes(at) < there) { // where it is to be seen
				at += 0.00001f;
			}
			const float each   = finer(at) * EYE / HEADSET;
			const int   middle = static_cast<int>(at * HEADSET), wide = static_cast<int>(APART / each / 2);
			int         light  = 0;
			for (int i = middle - wide; i <= middle + wide; i++) {
				const int along = HEADSET / 8;
				light += seen.rgba[static_cast<size_t>(upright ? along * static_cast<int>(HEADSET) + i : i * static_cast<int>(HEADSET) + along) * 4 + 1] - GROUND;
			}
			const float share = static_cast<float>(light) * each / (LINE - GROUND);
			least             = std::min(least, share);
			most              = std::max(most, share);
		}
		std::printf("thin %s lines come through with %.2f to %.2f of their light\n", upright ? "upright" : "level", least, most);
		CHECK(least > 0.7f && most < 1.4f);
	}
}

// The way it was before, the better filter in the same size, and larger images where there is time. A headset of the size of a real one, made smaller by 2.5.
void Sharp(MadeUpCoder& coder) {
	const FinePicture letters(coder, 816, 688, 864);
	const auto        plain = letters.See(coder, "plain", 2, 40);
	const auto        same  = letters.See(coder, "100", 2, 40);
	const auto        usual = letters.See(coder, "", 2, 40);
	const auto        most  = letters.See(coder, "200", 2, 40);
	CHECK(plain.width == 688 && same.width == 688 && usual.width == 1024 && most.width == 1376);
	CHECK(same.middle > plain.middle && same.all > plain.all);
	CHECK(usual.middle > plain.middle + 3 && usual.all > plain.all + 1);
	CHECK(most.middle > usual.middle + 1);

	// The time is up: back to the headset's own size, and the report says it.
	const auto folder = std::filesystem::absolute(OwnName("headset-tests-sharp"));
	std::filesystem::create_directories(folder);
	{
		ReportFile report;
		CHECK(report.Open(folder));
		Stage s(coder, {.eye_width = 688, .eye_height = 688, .says = 2});
		s.screen->Use(&report, g_folder);
		const auto play = [&] {
			for (int i = 0; i < 40; i++) {
				s.feed.Put(letters.coded);
				s.Step();
			}
			return s.headset.Layers().empty() ? 0 : s.headset.Layers()[0].width;
		};
		CHECK(play() == 1024 && s.screen->Figures().eyes_width == 1024);
		const uint32_t chains = s.headset.Chains();
		s.headset.Says(20000);
		CHECK(play() == 688 && s.screen->Figures().eyes_width == 688 && s.headset.Chains() == chains); // in the same images
		report.Close();
	}
	std::ifstream     in(folder / "report.txt", std::ios::binary);
	const std::string text {std::istreambuf_iterator<char>(in), {}};
	CHECK(text.find("drawn at 150 % of the headset's size and not at 100") != std::string::npos && text.find("drawn at 100 % of the headset's size and not at 150") != std::string::npos);
	in.close();
	std::filesystem::remove_all(folder);
	const MadeUpVideo even {.width = 800, .height = 600, .eyes = true, .marks = false};
	const auto        shows = [&](Stage& of) {
		const auto coded = of.Coded(even, 1);
		for (int i = 0; i < 40; i++) {
			of.feed.Put(coded);
			of.Step();
		}
		const auto layers = of.headset.Layers();
		return layers.size() == 1 ? std::pair(layers[0].width, layers[0].height) : std::pair(0u, 0u);
	};
	{ // A picture that is no finer anywhere than it is asked for: no larger images than it has pixels.
		Stage s(coder, {.eye_width = 688, .eye_height = 688, .says = 2});
		CHECK(shows(s) == std::pair(800u, 688u));
	}
	{ // No memory for the larger ones: then as large as the headset wants them, and next to no picture is lost by that.
		Stage s(coder, {.eye_width = 688, .eye_height = 688, .says = 2, .most_room = 700});
		CHECK(shows(s) == std::pair(688u, 688u) && s.feed.AllShown().size() >= 38);
	}
}

std::vector<uint8_t> MenuPixels(uint32_t width, uint32_t height) { // clear, with a half dark box and a red one that is whole
	std::vector<uint8_t> rgba(size_t {width} * height * 4);
	for (uint32_t y = 0; y < height; y++) {
		for (uint32_t x = 0; x < width; x++) {
			uint8_t* p = &rgba[(size_t {y} * width + x) * 4];
			if (x < width / 2 && y < height / 2) {
				p[3] = 128;
			} else if (x >= width / 2 && y >= height / 2) {
				p[0] = 200, p[3] = 255;
			}
		}
	}
	return rgba;
}

void Menu(MadeUpCoder& coder) {
	Stage s(coder);
	s.headset.Head({{0, 0, 0, 1}, {0, 1.6f, 0}});
	s.Steps(3);
	const MadeUpVideo flat {.width = 1280, .height = 720, .marks = false};
	const MadeUpVideo eyes {.width = 512, .height = 512, .eyes = true, .marks = false};
	const auto        menu = MenuPixels(1280, 720);
	s.feed.PutOverlay(menu.data(), 1280, 720, true);
	s.Step();
	CHECK(s.headset.Layers().size() == 1 && Near(s.headset.Layers()[0].pose.position, {0, 1.6f, -2.4f})); // also without a picture of the title
	for (const bool around: {false, true}) {
		s.feed.PutOverlay(nullptr, 0, 0, false);
		s.feed.Put(around ? s.Coded(eyes, 3, s.look.state.head, LENSES) : s.Coded(flat, 3));
		s.Step();
		CHECK(s.headset.Layers().size() == 1);
		const auto plain = s.headset.See(0, 600, 600);
		s.feed.PutOverlay(menu.data(), 1280, 720, true);
		s.Step();
		const auto  layers = s.headset.Layers();
		const auto  seen   = s.headset.See(0, 600, 600);
		const float away   = around ? 1.5f : 2.4f;
		CHECK(layers.size() == 2 && layers[0].around == around && Near(layers[1].pose.position, {0, 1.6f, -away}) && Near(layers[1].size[0], away * 1.28f));
		const auto place = [&](float x, float y) { return s.headset.Find(0, {x * away * 0.64f, 1.6f + y * away * 0.36f, -away}); };
		const auto dark = place(-0.5f, 0.5f), red = place(0.5f, -0.5f), clear = place(0.5f, 0.5f);
		const auto *p = plain.At(dark[0], dark[1]), *q = seen.At(dark[0], dark[1]);
		// Mixed as on a screen: half the number, but for a little, and not half the light, which would be about 0.73 of it.
		CHECK(std::abs(q[0] - p[0] * 127 / 255) <= 6 && std::abs(q[1] - p[1] * 127 / 255) <= 6 && std::abs(q[2] - p[2] * 127 / 255) <= 6);
		q = seen.At(red[0], red[1]);
		CHECK(std::abs(q[0] - 200) <= 2 && q[1] <= 2 && q[2] <= 2);
		p = plain.At(clear[0], clear[1]);
		q = seen.At(clear[0], clear[1]);
		CHECK(std::abs(q[0] - p[0]) <= 1 && std::abs(q[1] - p[1]) <= 1);
	}
	// A part of it, while the runtime holds back its images: it comes later, and with it what changed before.
	auto changed = menu;
	for (uint32_t y = 400; y < 700; y++) {
		for (uint32_t x = 700; x < 1200; x++) {
			changed[(size_t {y} * 1280 + x) * 4]     = 0;
			changed[(size_t {y} * 1280 + x) * 4 + 1] = 200;
		}
	}
	s.headset.HoldBackImages(3);
	s.feed.PutOverlayPart(changed.data(), {.width = 1280, .height = 720, .x = 700, .y = 400, .part_width = 500, .part_height = 150, .wants_input = true});
	s.Step();
	s.feed.PutOverlayPart(changed.data(), {.width = 1280, .height = 720, .x = 700, .y = 550, .part_width = 500, .part_height = 150, .wants_input = true});
	s.Steps(4);
	const auto seen = s.headset.See(0, 600, 600);
	for (const float down: {0.0f, 450.0f - 360, 600.0f - 360}) {
		const auto at = s.headset.Find(0, {(950.0f / 640 - 1) * 1.5f * 0.64f, 1.6f - std::max(down, 60.0f) / 360 * 1.5f * 0.36f, -1.5f});
		CHECK(seen.At(at[0], at[1])[1] > 190 && seen.At(at[0], at[1])[0] < 10);
	}
	// A runtime that goes back to an older image of a menu that stands still shows the same one, and when all of them have it nothing is drawn any more.
	s.Steps(3);
	for (const uint32_t older: {1, 2}) {
		s.headset.ShowOlder(older);
		CHECK(s.headset.See(0, 600, 600).rgba == seen.rgba);
	}
	s.headset.ShowOlder(0);
	const uint32_t drawn = s.headset.Drawn();
	s.Steps(5);
	CHECK(s.headset.Drawn() == drawn);
	// Also when an image comes twice: the others get it all the same.
	s.feed.PutOverlay(menu.data(), 1280, 720, true);
	s.headset.GiveSame(2);
	s.Steps(6);
	const auto again = s.headset.See(0, 600, 600);
	CHECK(again.rgba != seen.rgba);
	for (const uint32_t older: {1, 2}) {
		s.headset.ShowOlder(older);
		CHECK(s.headset.See(0, 600, 600).rgba == again.rgba);
	}
	s.headset.ShowOlder(0);
	const uint32_t then = s.headset.Drawn();
	s.Steps(5);
	CHECK(s.headset.Drawn() == then);
	// A very fine one is made smaller first.
	const auto fine = MenuPixels(3840, 2160);
	s.feed.PutOverlay(fine.data(), 3840, 2160, true);
	s.Step();
	CHECK(s.headset.Layers().size() == 2 && s.headset.Layers()[1].width == 1776 && s.headset.Layers()[1].height == 999);
	const auto shrunk = s.headset.See(0, 600, 600);
	const auto red   = s.headset.Find(0, {0.5f * 1.5f * 0.64f, 1.6f - 0.5f * 1.5f * 0.36f, -1.5f});
	CHECK(std::abs(shrunk.At(red[0], red[1])[0] - 200) <= 2 && shrunk.At(red[0], red[1])[1] <= 2);
	// Lines of one pixel, white and black by turns, more than the headset can show: they become an even grey, and no pixel counts twice or not at all.
	std::vector<uint8_t> lines(size_t {3840} * 2160 * 4, 255);
	for (size_t i = 0; i < lines.size() / 4; i += 2) {
		lines[i * 4] = lines[i * 4 + 1] = lines[i * 4 + 2] = 0;
	}
	s.feed.PutOverlay(lines.data(), 3840, 2160, true);
	s.Step();
	const auto grey = s.headset.See(0, 600, 600);
	int        low = 255, high = 0;
	for (int x = -40; x <= 40; x++) {
		const int is = grey.At(red[0] + static_cast<float>(x) / 600, red[1])[0];
		low          = std::min(low, is);
		high         = std::max(high, is);
	}
	CHECK(low >= 115 && high <= 140 && low < high); // (the least and the most white that falls on one is 1 and 1.16 of 2.16)
	s.feed.PutOverlay(nullptr, 0, 0, false);
	s.Step();
	CHECK(s.headset.Layers().size() == 1);
}

// The emulator's performance figures at a controller, at its lower end or on the wrist, and the menu as before.
void FiguresAtHand(MadeUpCoder& coder) {
	constexpr uint32_t WIDTH = 1280, HEIGHT = 1040, MENU = 720;
	constexpr OverlayArea AT = {20, 740, 800, 280, OverlayAt::LeftHand, 180};
	// Above: a menu with a red bar at its lower edge. Below: figures whose left half is green and whose right half is blue.
	std::vector<uint8_t> sheet(size_t {WIDTH} * HEIGHT * 4);
	const auto fill = [&](const OverlayArea& a, std::array<uint8_t, 4> c) {
		for (uint32_t y = a.y; y < a.y + a.height; y++) {
			for (uint32_t x = a.x; x < a.x + a.width; x++) {
				std::copy(c.begin(), c.end(), sheet.begin() + static_cast<std::ptrdiff_t>((size_t {y} * WIDTH + x) * 4));
			}
		}
	};
	fill({0, 680, WIDTH, 40}, {200, 0, 0, 255});
	fill({AT.x, AT.y, AT.width / 2, AT.height}, {0, 200, 0, 255});
	fill({AT.x + AT.width / 2, AT.y, AT.width / 2, AT.height}, {0, 0, 200, 255});
	// Of the left hand: the back of it is turned to the eyes, and the controller (`forearm` 0) or the forearm (40 degrees from the controller's line) lies across, with the hand on the right.
	// `over`: the hand is turned so many degrees about that line, away from the eyes. The right one is the mirror image.
	const auto across = [](size_t hand, float forearm, float over) {
		const float   a = forearm * 0.0174533f, t = (36 + over) * 0.0174533f;
		const Vector3 out = {0, std::sin(t), std::cos(t)}, outer = {0, std::cos(t), -std::sin(t)}; // out of the back of the hand; to the side of the little finger
		Vector3       x = {0, -out[1], -out[2]}, y {}, z {};
		for (size_t i = 0; i < 3; i++) {
			const float way = i == 0 ? -1.0f : 0.0f; // to the elbow
			y[i]            = std::sin(a) * way - std::cos(a) * outer[i];
			z[i]            = std::cos(a) * way + std::sin(a) * outer[i];
		}
		if (hand == 1) {
			x = {0, -x[1], -x[2]};
			y[0] = -y[0];
			z[0] = -z[0];
		}
		return Pose {FromAxes(x, y, z), {0, 1.35f, -0.35f}};
	};
	// The handle stands nearly upright before him, as one holds a controller to look at it. Turned about the upright by `over` degrees.
	const auto stands = [](float over) {
		const float   lean = 20 * 0.0174533f, t = over * 0.0174533f;
		const auto    about = [t](const Vector3& v) { return Vector3 {std::cos(t) * v[0] + std::sin(t) * v[2], v[1], std::cos(t) * v[2] - std::sin(t) * v[0]}; };
		return Pose {FromAxes(about({1, 0, 0}), about({0, std::sin(lean), std::cos(lean)}), about({0, -std::cos(lean), std::sin(lean)})), {0, 1.35f, -0.35f}};
	};
	const MadeUpVideo flat {.width = 1280, .height = 720, .marks = false};
	const auto upright = [](const std::array<float, 4>& q) { return std::abs(Turned(q, {1, 0, 0})[1]); };

	for (const OverlayAt at: {OverlayAt::LeftHand, OverlayAt::RightHand, OverlayAt::LeftSleeve, OverlayAt::RightSleeve}) {
		const size_t hand   = at == OverlayAt::LeftHand || at == OverlayAt::LeftSleeve ? 0 : 1;
		const float  side   = hand == 0 ? -1.0f : 1.0f;
		const bool   sleeve = at == OverlayAt::LeftSleeve || at == OverlayAt::RightSleeve;
		Stage s(coder);
		const auto down = [&](float pitch) { return Pose {{std::sin(-pitch / 2), 0, 0, std::cos(pitch / 2)}, {0, 1.6f, 0}}; };
		s.headset.Head(down(0.6f)); // he looks at the hands
		const auto holds = [&](float over) { return sleeve ? across(hand, 60.0f, over) : stands(over); };
		const Pose reads = holds(0);
		s.headset.Hold(hand, reads);
		s.Steps(3);
		s.feed.Put(s.Coded(flat, 3));
		auto area = AT;
		area.at   = at;
		s.feed.PutOverlayPart(sheet.data(), {.width = WIDTH, .height = HEIGHT, .part_width = WIDTH, .part_height = HEIGHT, .apart = area});
		s.Steps(2);
		const auto layers = s.headset.Layers();
		CHECK(layers.size() == 3);
		if (layers.size() != 3) {
			continue;
		}
		const auto &menu = layers[1], &figures = layers[2];
		CHECK(menu.width == WIDTH && menu.height == MENU + 20 && Near(menu.size[1] / menu.size[0], 740.0f / 1280));
		CHECK(figures.width == AT.width && figures.height == AT.height && Near(figures.size[1] / figures.size[0], 0.35f) && Near(figures.size[0], 0.18f));
		// On the arm towards the elbow; at the controller below its lower end and to the side of the other hand. Turned to the eyes, with lines that read from left to right.
		const auto& p = figures.pose.position;
		const auto line = Turned(figures.pose.orientation, {1, 0, 0}), above = Turned(figures.pose.orientation, {0, 1, 0}), front = Turned(figures.pose.orientation, {0, 0, 1});
		std::printf("figures at %u: middle %.3f %.3f %.3f, line %.2f %.2f %.2f, front %.2f %.2f %.2f\n", static_cast<unsigned>(at), p[0], p[1], p[2], line[0], line[1], line[2], front[0], front[1], front[2]);
		if (sleeve) {
			CHECK(p[0] * side > 0.08f && p[0] * side < 0.2f && std::abs(p[1] - 1.35f) < 0.08f);
			CHECK(line[0] > 0.95f && front[2] > 0.3f && front[1] > 0.3f && upright(figures.pose.orientation) < 0.25f);
		} else {
			CHECK(p[0] * side < -0.12f && p[0] * side > -0.16f && p[1] + above[1] * figures.size[1] / 2 < 1.32f && p[1] + above[1] * figures.size[1] / 2 > 1.27f);
			CHECK(line[0] > 0.999f && front[2] > 0.5f && front[1] > 0.5f && upright(figures.pose.orientation) < 0.01f);
		}
		const auto seen  = s.headset.See(0, 1000, 1000);
		const auto point = [&](float along) {
			const auto to = s.headset.Find(0, {p[0] + line[0] * along, p[1] + line[1] * along, p[2] + line[2] * along});
			return std::array<int, 3> {seen.At(to[0], to[1])[0], seen.At(to[0], to[1])[1], seen.At(to[0], to[1])[2]};
		};
		const auto left = point(-0.05f), right = point(0.05f);
		CHECK(left[1] > 190 && left[2] < 10 && right[2] > 190 && right[1] < 10 && left[0] < 10 && right[0] < 10);

		// Twice as wide: the end at the wrist stays where it is, and the upper corner at the controller.
		auto wider     = area;
		wider.width_mm = 360;
		s.feed.PutOverlayPart(sheet.data(), {.width = WIDTH, .height = HEIGHT, .part_width = WIDTH, .part_height = HEIGHT, .apart = wider});
		s.Steps(2);
		const auto large = s.headset.Layers()[2];
		const auto stays = [&](const auto& layer) {
			const float x = (sleeve ? -side : side) * layer.size[0] / 2, y = sleeve ? 0 : layer.size[1] / 2;
			const auto& m = layer.pose.position;
			return Vector3 {m[0] + line[0] * x + above[0] * y, m[1] + line[1] * x + above[1] * y, m[2] + line[2] * x + above[2] * y};
		};
		const auto was = stays(figures), is = stays(large);
		CHECK(Near(large.size[0], 0.36f) && std::hypot(was[0] - is[0], was[1] - is[1], was[2] - is[2]) < 0.001f);
		s.feed.PutOverlayPart(sheet.data(), {.width = WIDTH, .height = HEIGHT, .part_width = WIDTH, .part_height = HEIGHT, .apart = area});
		s.Steps(2);

		// He looks up at the title: nothing of them is there, also with the controller before him.
		s.headset.Head(down(-0.5f));
		s.Steps(2);
		CHECK(s.headset.Layers().size() == 2);
		s.headset.Head(down(0.6f));
		s.Steps(2);
		CHECK(s.headset.Layers().size() == 3);
		// He looks there, but they are turned away: by a little they stay, by a third of a turn they do not, and come only when they are turned to him again.
		const float some = sleeve ? 50.0f : 76.0f;
		for (const auto& [over, seen_too]: {std::pair {some, true}, std::pair {120.0f, false}, std::pair {-120.0f, false}, std::pair {some, false}}) {
			s.headset.Hold(hand, holds(sleeve ? over : over * side));
			s.Steps(2);
			std::printf("turned by %.0f: %zu layers\n", over, s.headset.Layers().size());
			CHECK(s.headset.Layers().size() == (seen_too ? 3u : 2u));
		}
		s.headset.Hold(hand, reads);
		s.Steps(2);
		CHECK(s.headset.Layers().size() == 3);
		// The controller is on and nobody knows where: they are nowhere either, and are not thrown before his eyes each time that a hand is behind him.
		s.headset.Flags(hand, 0);
		s.Steps(2);
		CHECK(s.headset.Layers().size() == 2);
		s.headset.Flags(hand, std::nullopt);
		// It is off: in view, at the upper edge.
		s.headset.Hold(hand, std::nullopt);
		s.Steps(2);
		const auto without = s.headset.Layers();
		CHECK(without.size() == 3 && Near(without[1].pose.position[0], without[2].pose.position[0]) && without[1].pose.position[1] > without[2].pose.position[1] && without[1].size[0] < without[2].size[0]); // (the menu is over them)
		s.headset.Hold(hand, reads);
		s.Steps(2);
		CHECK(s.headset.Layers().size() == 3 && s.headset.Layers()[2].size[0] < 0.25f);
		// A host that gives them no place of their own, as an older one: all is in view.
		s.feed.PutOverlay(sheet.data(), WIDTH, MENU, true);
		s.Steps(2);
		CHECK(s.headset.Layers().size() == 2 && s.headset.Layers()[1].height == MENU);
		// Nothing but the figures.
		s.feed.PutOverlayPart(sheet.data(), {.width = WIDTH, .height = HEIGHT, .part_width = WIDTH, .part_height = HEIGHT, .apart = {0, 0, WIDTH, HEIGHT, at}});
		s.Steps(2);
		CHECK(s.headset.Layers().size() == 2 && s.headset.Layers()[1].size[0] < 0.25f);
	}
}

// At the corners they are far apart, all of them within what both eyes see, and as large everywhere. The menu is over them.
void FiguresInView(MadeUpCoder& coder) {
	constexpr uint32_t WIDTH = 1280, HEIGHT = 1000;
	const std::vector<uint8_t> sheet(size_t {WIDTH} * HEIGHT * 4, 255);
	const MadeUpVideo          flat {.width = 1280, .height = 720, .marks = false}, eyes {.width = 1280, .height = 640, .eyes = true, .marks = false};
	for (const bool around: {false, true}) {
		Stage s(coder);
		s.headset.Head({{0, 0, 0, 1}, {0, 1.6f, 0}});
		s.Steps(3);
		s.feed.Put(s.Coded(around ? eyes : flat, 1));
		std::array<Vector3, 6> at = {};
		for (size_t i = 0; i < at.size(); i++) {
			s.feed.PutOverlayPart(sheet.data(), {.width = WIDTH, .height = HEIGHT, .part_width = WIDTH, .part_height = HEIGHT, .apart = {0, 720, 600, 280, static_cast<OverlayAt>(static_cast<size_t>(OverlayAt::TopLeft) + i), 600}});
			s.Steps(3);
			const auto layers = s.headset.Layers();
			CHECK(layers.size() == 3);
			if (layers.size() != 3) {
				return;
			}
			const auto &figures = layers[1], &menu = layers[2];
			const auto& p       = figures.pose.position;
			at[i]               = {p[0] / -p[2], (p[1] - menu.pose.position[1]) / -p[2], p[2]};
			CHECK(figures.height == 280 && menu.height == 720 && Near(figures.size[0] / -p[2], 0.4f) && Near(figures.size[1] / figures.size[0], 280.0f / 600));
		}
		for (const auto& p: at) {
			std::printf("%s: middle at %.1f, %.1f degrees\n", around ? "all around" : "flat", std::atan(p[0]) * 57.2958f, std::atan(p[1]) * 57.2958f);
		}
		const float side = at[2][0], high = at[0][1] - at[5][1];
		CHECK(side > (around ? 0.48f : 0.42f) && high > (around ? 0.85f : 0.5f)); // (they were 0.28 and 0.2 apart)
		CHECK(side + 0.2f < (around ? 0.84f : 0.65f) && at[0][1] + 0.1f < (around ? 0.98f : 0.37f));
		CHECK(Near(at[0][0], -side) && Near(at[3][0], side) && Near(at[5][0], -side) && std::abs(at[1][0]) < 0.001f && std::abs(at[4][0]) < 0.001f);
		CHECK(Near(at[1][1], at[0][1]) && Near(at[2][1], at[0][1]) && Near(at[3][1], at[5][1]) && Near(at[4][1], at[5][1]));
	}
}

// While the emulator's menu is open the other hand can take them and put them elsewhere.
void FiguresMoved(MadeUpCoder& coder) {
	constexpr uint32_t WIDTH = 1280, HEIGHT = 1040;
	static constexpr Vector3 HAND = {0, 1.3f, -0.35f};
	const std::vector<uint8_t> sheet(size_t {WIDTH} * HEIGHT * 4, 255);
	const MadeUpVideo          flat {.width = 1280, .height = 720, .marks = false};
	const auto span = [](const Vector3& a, const Vector3& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); };
	const auto plus = [](const Vector3& a, const Vector3& b) { return Vector3 {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; };
	// A hand at `from` that points at `to`.
	const auto points = [&](const Vector3& from, const Vector3& to) {
		const float   length = span(from, to);
		const Vector3 z      = {(from[0] - to[0]) / length, (from[1] - to[1]) / length, (from[2] - to[2]) / length};
		const float   flat_z = std::hypot(z[0], z[2]);
		const Vector3 x      = {z[2] / flat_z, 0, -z[0] / flat_z};
		return Pose {FromAxes(x, {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]}, z), from};
	};
	// For a sleeve the back of the hand is turned to him, a little upwards; for the controller its handle stands upright before him.
	const auto holds = [](size_t hand, bool sleeve) {
		const float side = hand == LEFT ? 1.0f : -1.0f;
		return Pose {sleeve ? FromAxes({0, 0, -side}, {0, 1, 0}, {side, 0, 0}) : FromAxes({1, 0, 0}, {0, 0, 1}, {0, -1, 0}), HAND};
	};
	struct Put {
		OverlayAt    at;
		FigurePlaces places;
		Vector3      where;
	};
	std::vector<Put>       left_ones, right_ones;
	std::array<Vector3, 4>      stand = {};
	for (const OverlayAt at: {OverlayAt::LeftHand, OverlayAt::RightHand, OverlayAt::LeftSleeve, OverlayAt::RightSleeve}) {
		const size_t hand   = at == OverlayAt::LeftHand || at == OverlayAt::LeftSleeve ? LEFT : RIGHT, other = 1 - hand;
		const bool   sleeve = at == OverlayAt::LeftSleeve || at == OverlayAt::RightSleeve;
		const std::string grip = std::string(hand == LEFT ? "right" : "left") + "/input/squeeze/value", stick = std::string(hand == LEFT ? "right" : "left") + "/input/thumbstick/click";
		Stage s(coder);
		s.headset.Head({{std::sin(0.25f), 0, 0, std::cos(0.25f)}, {0, 1.6f, 0}}); // he looks over his hands, and up
		const float   side = hand == LEFT ? 1.0f : -1.0f;
		const Pose    held = holds(hand, sleeve);
		s.headset.Hold(hand, held);
		s.headset.Hold(other, Pose {{0, 0, 0, 1}, {-side * 0.5f, 1, 0}}); // past them
		s.Steps(3);
		s.feed.Put(s.Coded(flat, 1));
		const auto show = [&](bool open) {
			s.feed.PutOverlayPart(sheet.data(), {.width = WIDTH, .height = HEIGHT, .part_width = WIDTH, .part_height = HEIGHT, .wants_input = open, .apart = {20, 740, 800, 280, at, 200}});
			s.Steps(3);
		};
		const auto count = [&] { return s.headset.Layers().size(); };
		const auto where = [&] { return s.headset.Layers()[2].pose.position; };
		const auto at_is = [&] { const auto p = where(); return Vector3 {p[0], p[1], p[2]}; };
		// Closed: they are as they were, and the other hand may do what it likes.
		show(false);
		CHECK(count() == 2);
		// Open: they are there without a look, and a ray only when it meets them.
		show(true);
		CHECK(count() == 3);
		if (count() != 3) {
			continue;
		}
		const Vector3 first = at_is();
		stand[static_cast<size_t>(at) - 1] = first;
		const Vector3 from  = {-side * 0.1f, 1.2f, 0.1f};
		s.headset.Set(grip, 1); // beside them: that is for somebody else, also when it comes to them afterwards
		s.Steps(2);
		CHECK(s.look.controllers.hands[other].squeeze > 0.9f);
		s.headset.Hold(other, points(from, first));
		s.Steps(3);
		CHECK(count() == 5 && span(at_is(), first) < 0.001f && s.look.controllers.hands[other].squeeze > 0.9f);
		s.headset.Set(grip, 0);
		s.Steps(2);
		s.headset.Set(grip, 0.3f); // on its way: nobody hears of it
		s.Steps(2);
		CHECK(s.look.controllers.hands[other].squeeze == 0);
		s.headset.Set(grip, 1);
		s.Steps(2);
		CHECK(s.look.controllers.hands[other].squeeze == 0 && span(at_is(), first) < 0.001f && !s.look.figures);
		const Vector3 by    = {side * 0.03f, 0.06f, 0.04f};
		const auto    moved = points(from, first);
		s.headset.Hold(other, Pose {moved.orientation, plus(from, by)});
		s.Steps(2);
		CHECK(span(at_is(), plus(first, by)) < 0.002f && !s.look.figures);
		s.headset.Set(grip, 0);
		std::optional<FigurePlaces> places;
		for (int i = 0; i < 4; i++) {
			s.Step();
			CHECK(!s.look.figures || !places);
			places = s.look.figures ? s.look.figures : places;
		}
		CHECK(places && places->hand.has_value() != sleeve && places->sleeve.has_value() == sleeve);
		if (!places) {
			continue;
		}
		// What is kept on this device comes back as it was.
		CHECK(SettingsFile::Read(SettingsFile::Text({.figures = *places})).figures.hand.has_value() != sleeve);
		// It is let go: they stay with the one hand, and the other one takes nothing along.
		s.headset.Hold(other, Pose {{0, 0, 0, 1}, {-side * 0.5f, 1, 0}});
		s.headset.Hold(hand, Pose {held.orientation, plus(HAND, {0, 0.1f, 0})});
		s.Steps(3);
		CHECK(count() == 3 && span(at_is(), plus(plus(first, by), {0, 0.1f, 0})) < 0.002f);
		s.headset.Hold(hand, held);
		(hand == LEFT ? left_ones : right_ones).push_back({at, *places, plus(first, by)});
		// No farther from the hand than they can be reached there. And the stick puts them back.
		s.headset.Hold(other, points(from, plus(first, by)));
		s.Steps(3);
		s.headset.Set(grip, 1);
		s.Steps(2);
		const auto away = points(from, plus(first, by));
		s.headset.Hold(other, Pose {away.orientation, plus(from, {0, 1, 0})});
		s.Steps(2);
		CHECK(span(at_is(), HAND) < 0.4f + 0.11f && span(at_is(), HAND) > 0.28f);
		s.headset.Set(stick, 1);
		s.Steps(2);
		CHECK(span(at_is(), first) < 0.001f && (s.look.controllers.held & (1u << static_cast<uint32_t>(other == LEFT ? PadButton::LeftStick : PadButton::RightStick))) == 0);
		s.headset.Set(stick, 0);
		s.headset.Set(grip, 0);
		s.Steps(2);
		// The menu closes while they are held: they stay, and the grip is nobody's until it is let go.
		s.headset.Hold(other, points(from, first));
		s.Steps(3);
		s.headset.Set(grip, 1);
		s.Steps(2);
		s.headset.Hold(other, Pose {moved.orientation, plus(from, by)});
		s.Steps(2);
		show(false);
		CHECK(s.look.controllers.hands[other].squeeze == 0);
		s.headset.Hold(other, points(from, first));
		s.Steps(2);
		show(true);
		CHECK(span(at_is(), plus(first, by)) < 0.002f);
	}
	// What was put at the left hand is at the right one in the place that is its mirror image, and stays there from one start to the next.
	CHECK(left_ones.size() == 2 && right_ones.size() == 2);
	for (size_t i = 0; i < std::min(left_ones.size(), right_ones.size()); i++) {
		Stage s(coder);
		s.screen->FiguresAt(SettingsFile::Read(SettingsFile::Text({.figures = left_ones[i].places})).figures);
		s.headset.Head({{0, 0, 0, 1}, {0, 1.6f, 0}});
		s.headset.Hold(RIGHT, holds(RIGHT, right_ones[i].at == OverlayAt::RightSleeve));
		s.Steps(3);
		s.feed.Put(s.Coded(flat, 1));
		s.feed.PutOverlayPart(sheet.data(), {.width = WIDTH, .height = HEIGHT, .part_width = WIDTH, .part_height = HEIGHT, .wants_input = true, .apart = {20, 740, 800, 280, right_ones[i].at, 200}});
		s.Steps(3);
		CHECK(s.headset.Layers().size() == 3);
		if (s.headset.Layers().size() == 3) {
			const auto  layer = s.headset.Layers()[2];
			CHECK(span({layer.pose.position[0], layer.pose.position[1], layer.pose.position[2]}, right_ones[i].where) < 0.002f);
		}
	}
	CHECK(std::abs(stand[0][0] + stand[1][0]) < 0.001f && std::abs(stand[2][0] + stand[3][0]) < 0.001f);
}

// Taken off, lost, and all that.
void Troubles(MadeUpCoder& coder) {
	const MadeUpVideo video {.width = 640, .height = 360, .marks = false};
	for (const bool stops: {false, true}) {
		Stage s(coder, {.stops = stops});
		s.feed.Put(s.Coded(video, 1));
		s.Steps(3);
		CHECK(s.look.state.worn && s.look.focused);
		s.headset.TakeOff();
		s.Step();
		CHECK(!s.look.focused && (!stops || !s.look.state.worn));
		CHECK(s.Until([&] { return !s.look.state.worn; }, 2 * SECOND_US) && s.headset.Layers().empty() && s.headset.IsRunning() != stops);
		const uint64_t number = s.look.state.number;
		s.feed.Put(s.Coded(video, 2));
		s.Steps(4);
		CHECK(s.look.state.number == number + 4 && !s.look.state.head == stops); // the title is told all the while
		s.headset.PutOn();
		CHECK(s.Until([&] { return s.headset.Layers().size() == 1; }) && s.look.state.worn && s.look.state.number > number);
		CHECK(s.headset.Sessions() == (stops ? 2u : 1u) && s.screen->Figures().lost == 0);
		s.headset.OwnMenu(true); // it is seen behind the headset's own menu, and has no buttons
		s.Step();
		CHECK(!s.look.focused && s.look.state.worn && s.headset.Layers().size() == 1);
		s.headset.OwnMenu(false);
		s.Step();
		CHECK(s.look.focused && !s.look.over);
		s.headset.Quit();
		s.Step();
		CHECK(s.look.over);
	}
	{ // Its software goes, and so does the graphics card. Each time all comes back, with the last picture.
		Stage s(coder);
		s.feed.Put(s.Coded(video, 1));
		s.Steps(3);
		const auto menu = MenuPixels(320, 180);
		s.feed.PutOverlay(menu.data(), 320, 180, true);
		s.Step();
		const auto     before = s.headset.See(0, 300, 300);
		const uint64_t number = s.look.state.number;
		s.headset.Lose();
		s.Step();
		CHECK(!s.look.state.worn && !s.look.over);
		s.headset.Plug(false);
		s.Until([] { return false; }, 1500000);
		CHECK(!s.headset.IsRunning());
		s.headset.Plug(true);
		CHECK(s.Until([&] { return s.headset.Layers().size() == 2; }) && s.screen->Figures().lost == 1 && s.look.state.number > number);
		CHECK(Alike(s.headset.See(0, 300, 300), before) > 45);
		s.screen->PretendLost();
		s.feed.Put(s.Coded(video, 1));
		s.Step();
		CHECK(s.Until([&] { return s.screen->Figures().lost == 2 && s.headset.Layers().size() == 2; }));
		CHECK(Alike(s.headset.See(0, 300, 300), before) > 45);
	}
	{ // Its software ends: that is said, and it is started again.
		Stage s(coder);
		s.Steps(3);
		CHECK(!s.look.lost);
		s.headset.Lose();
		s.Steps(1);
		CHECK(s.look.lost && s.headset.Sessions() == 1 && !s.headset.IsRunning());
		CHECK(s.Until([&] { return s.headset.Sessions() == 2; }, 3 * SECOND_US) && !s.look.lost);
	}
	{ // Pictures that are refused: some are nothing, many are a loss.
		Stage s(coder);
		s.feed.Put(s.Coded(video, 1));
		s.Steps(3);
		s.headset.RefusePictures(5);
		s.Steps(8);
		CHECK(s.headset.Layers().size() == 1 && s.screen->Figures().lost == 0);
		s.headset.RefusePictures(30);
		s.Steps(21);
		CHECK(!s.look.focused);
		s.headset.RefusePictures(0);
		CHECK(s.Until([&] { return s.headset.Layers().size() == 1; }) && s.screen->Figures().lost == 1);
	}
	{ // No images for a while: the old picture stays, then the newest is seen.
		Stage s(coder);
		s.feed.Put(s.Coded(video, 1));
		s.Steps(3);
		const auto first = s.headset.See(0, 200, 200);
		s.headset.HoldBackImages(3);
		s.feed.Put(s.Coded(video, 60));
		s.Steps(2);
		CHECK(s.headset.See(0, 200, 200).rgba == first.rgba);
		s.Steps(3);
		CHECK(s.headset.See(0, 200, 200).rgba != first.rgba && s.feed.AllShown().size() == 2);
	}
	{ // One of another size meanwhile: nothing goes out that was never drawn into.
		Stage s(coder);
		s.feed.Put(s.Coded(video, 1));
		s.Steps(3);
		s.headset.HoldBackImages(30);
		s.feed.Put(s.Coded({.width = 1280, .height = 720, .marks = false}, 2));
		s.Steps(25);
		CHECK(s.headset.Layers().empty() && s.screen->Figures().lost == 0);
		CHECK(s.Until([&] { return s.headset.Layers().size() == 1 && s.headset.Layers()[0].width == 1280; }, 2 * SECOND_US));
	}
	{ // There is none yet.
		MadeUpHeadset headset({.plugged = false});
		MadeUpFeed    feed;
		HeadsetLook   look;
		Error         error;
		auto          screen = MakeHeadsetScreen(MadeUpHeadset::Way());
		CHECK(screen->Find(error) == HeadsetScreen::Found::NotNow && error.Any());
		CHECK(!screen->Begin(nullptr, feed, error));
		screen->WaitForOne();
		CHECK(screen->Begin(nullptr, feed, error));
		for (int i = 0; i < 25; i++) {
			CHECK(screen->Look(look, error) && screen->Draw(true, nullptr, error) && !look.state.worn);
		}
		CHECK(screen->Name().empty() && screen->Can().eyes_width == 0);
		headset.Plug(true);
		for (const uint64_t end = NowUs() + 5 * SECOND_US; NowUs() < end && !look.state.worn;) {
			CHECK(screen->Look(look, error) && screen->Draw(true, nullptr, error));
		}
		CHECK(look.state.worn && screen->FollowsEyes() && screen->Figures().lost == 0);
		screen->End();
		CHECK(headset.Broken().empty());
	}
	{
		MadeUpHeadset headset({.runtime = false});
		Error         error;
		const auto    screen = MakeHeadsetScreen(MadeUpHeadset::Way());
		CHECK(screen->Find(error) == HeadsetScreen::Found::No && error.Any());
		CHECK(MakeHeadsetScreen(nullptr)->Find(error) == HeadsetScreen::Found::No);
	}
}

// What a runtime may lack, and other kinds of images.
void Lacks(MadeUpCoder& coder) {
	const MadeUpVideo video {.width = 640, .height = 360, .marks = false};
	std::optional<Seen> first;
	for (const VkFormat format: {VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R16G16B16A16_SFLOAT}) {
		Stage s(coder, {.follows_eyes = false, .knows_worn = false, .knows_room = false, .knows_not = {"/aim/pose"}, .format = format});
		s.headset.Head(Upright(0.2f, {0, 1.6f, 0}));
		s.feed.Put(s.Coded(video, 9));
		s.headset.Hold(1, Pose {{0, 0, 0, 1}, {0.2f, 1.3f, -0.3f}});
		s.Steps(4);
		CHECK(!s.screen->FollowsEyes() && s.look.state.worn && !s.look.state.gaze && !s.look.state.seat_in_room && s.look.state.hands[1] && !s.look.state.hands[0]);
		CHECK(s.look.controllers.hands[1].grip && !s.look.controllers.hands[1].aim && !s.look.state.aims[1]); // nothing is put in its place
		const auto seen = s.headset.See(0, 300, 300);
		first           = first ? first : std::optional(seen);
		CHECK(!IsBlack(seen.At(0.5f, 0.5f)) && Alike(seen, *first) > 45);
	}
	Stage s(coder, {.format = VK_FORMAT_R5G6B5_UNORM_PACK16});
	CHECK(!s.begun && s.error.Any());
}

// A runtime that says 120 Hz and has put its display at 72, as the first real one that was tried; and what the wish for 120 does there.
void SlowDisplay(MadeUpCoder& coder) {
	const auto about = [](uint32_t rate, uint32_t hz) { return rate > hz * 990 && rate < hz * 1010; };
	const auto asked = [](const Stage& s) { return static_cast<size_t>(std::ranges::count_if(s.headset.Asked(), [](float r) { return r != 0; })); };
	{ // It is asked once and once more, and then no more. What it really has counts for the pictures and for the host.
		Stage s(coder, {.rate = 120, .rates = {120}, .stuck_at = 72});
		CHECK(s.screen->Can().rate == 120000);
		CHECK(s.Until([&] { return about(s.screen->Can().rate, 72); }));
		s.screen->Pace(72000);
		s.Until([] { return false; }, 3 * SECOND_US);
		const auto figures = s.screen->Figures();
		CHECK(asked(s) == 2 && about(s.screen->Can().rate, 72) && about(figures.rate, 72) && about(figures.said_rate, 120));
		CHECK(about(static_cast<uint32_t>(1000000000 / std::max<uint64_t>(s.feed.Every(), 1)), 72));
		const auto missed = figures.missed;
		s.Until([] { return false; }, SECOND_US);
		CHECK(s.screen->Figures().missed < missed + 10);
		// The same after it was taken off and put on.
		s.headset.TakeOff();
		s.Steps(3);
		s.headset.PutOn();
		s.Until([] { return false; }, SECOND_US);
		CHECK(about(s.screen->Can().rate, 72) && asked(s) == 2);
	}
	for (const uint32_t obeys_from: {1u, 2u}) { // It does as it is asked, or only when it is asked again.
		Stage s(coder, {.rate = 120, .rates = {120}, .stuck_at = 72, .obeys_from = obeys_from});
		s.Until([] { return false; }, 4 * SECOND_US);
		CHECK(asked(s) == obeys_from && about(s.screen->Can().rate, 120) && about(s.screen->Figures().rate, 120));
	}
	{ // One that cannot be asked.
		Stage s(coder, {.rate = 90, .stuck_at = 60.5f});
		CHECK(s.screen->Can().rate > 89000 && s.Until([&] { return about(s.screen->Can().rate, 60) || about(s.screen->Can().rate, 61); }) && s.headset.Asked().empty());
	}
	{ // Of four rates it gives only the lowest. The highest is tried twice, and those between them not at all; and at the next title nothing any more, and the host hears the right one at once.
		Stage s(coder, {.rate = 120, .rates = {72, 80, 90, 120}, .stuck_at = 72});
		const auto run = [&](uint64_t us) {
			bool above = false; // once it was measured
			for (const uint64_t end = NowUs() + us; NowUs() < end;) {
				s.screen->Pace(s.screen->Can().rate); // as the host agrees to it
				s.Step();
				above = above || s.screen->Figures().rate > 73000;
			}
			return above;
		};
		run(5 * SECOND_US);
		const auto     all  = s.headset.Asked();
		const auto     runs = [&](float rate) { return std::ranges::count(all, rate); };
		CHECK(about(s.screen->Can().rate, 72) && runs(120) == 2 && runs(90) == 0 && runs(80) == 0);
		CHECK(!run(SECOND_US));
		s.screen->End();
		CHECK(s.screen->Begin(nullptr, s.feed, s.error) && about(s.screen->Can().rate, 72));
		const size_t before = s.headset.Asked().size();
		s.Steps(3);
		CHECK(!run(3 * SECOND_US) && about(s.screen->Can().rate, 72));
		const auto then = s.headset.Asked();
		CHECK(std::all_of(then.begin() + static_cast<std::ptrdiff_t>(std::min(before, then.size())), then.end(), [](float rate) { return rate < 73; }));
	}
	{ // Of three rates it gives only the lowest: each is tried twice at most, whatever the title does.
		Stage s(coder, {.rate = 72, .rates = {72, 90, 120}, .stuck_at = 72});
		for (const uint64_t end = NowUs() + 9 * SECOND_US; NowUs() < end;) {
			s.screen->Pace(s.screen->Can().rate); // as the host agrees to it
			s.Step();
		}
		CHECK(about(s.screen->Can().rate, 72) && asked(s) <= 6);
	}
}

void Hands(MadeUpCoder& coder) {
	const auto bit = [](PadButton b) { return 1u << static_cast<uint32_t>(b); };
	{
		Stage s(coder);
		s.headset.Head(Upright(0, {0, 1.6f, 0}));
		s.headset.Hold(0, Pose {{0, 0, 0, 1}, {-0.2f, 1.3f, -0.3f}});
		s.headset.Hold(1, Pose {{0, 0, 0, 1}, {0.2f, 1.3f, -0.3f}});
		s.headset.Gaze(Vector3 {0.6f, 0, -0.8f});
		s.Steps(3);
		const auto& now = s.look.controllers;
		CHECK(now.hands[0].there && now.hands[1].there && s.look.state.hands[0] && Near(s.look.state.hands[0]->position, {-0.2f, -0.3f, -0.3f}));
		CHECK(s.look.state.gaze && Near(*s.look.state.gaze, {0.6f, 0, -0.8f}) && now.profile == "/interaction_profiles/valve/frame_controller_valve");
		s.headset.Set("right/input/a/click", 1);
		s.headset.Set("left/input/dpad_up/click", 1);
		s.headset.Set("left/input/bumper/click", 1);
		s.headset.Set("right/input/thumbstick/click", 1);
		s.headset.Set("right/input/trigger/value", 0.5f);
		s.headset.Set("left/input/squeeze/value", 2);
		s.headset.Stick(1, 0.5f, -1);
		s.Step();
		CHECK(now.held == (bit(PadButton::South) | bit(PadButton::Up) | bit(PadButton::LeftShoulder) | bit(PadButton::RightStick)));
		CHECK(now.Has(PadButton::Back) && now.Has(PadButton::Start) && !now.Has(PadButton::Guide));
		CHECK(Near(now.hands[1].trigger, 0.5f) && now.hands[0].squeeze == 1 && now.hands[1].stick_x == 0.5f && now.hands[1].stick_y == -1);
		s.headset.TakeShakes();
		for (const float strength: {1.0f, 0.0f}) {
			CHECK(s.screen->Look(s.look, s.error));
			s.screen->Shake({0, strength});
			CHECK(s.screen->Draw(true, nullptr, s.error));
		}
		const auto shakes = s.headset.TakeShakes();
		CHECK(!shakes.empty() && shakes[0].hand == 1 && Near(shakes[0].strength, 0.8f) && Near(shakes[0].ms, 25));
		s.headset.Hold(1, Pose {{NAN, 0, 0, 1}, {0, 0, 0}}); // not a number
		s.headset.Hold(0, std::nullopt);
		s.headset.Gaze(std::nullopt);
		s.Step();
		CHECK(!s.look.state.hands[1] && !s.look.state.hands[0] && !now.hands[0].there && !s.look.state.gaze);
	}
	Stage t(coder, {.controllers = "/interaction_profiles/oculus/touch_controller"});
	t.headset.Hold(0, Pose {{0, 0, 0, 1}, {-0.2f, 1.3f, -0.3f}});
	t.headset.Set("left/input/x/click", 1);
	t.headset.Set("left/input/squeeze/value", 1);
	t.headset.Set("left/input/menu/click", 1);
	t.Steps(3);
	CHECK(t.look.controllers.held == (bit(PadButton::West) | bit(PadButton::LeftShoulder) | bit(PadButton::Start)));
}

// Every place of each kind, one at a time: it is what it is taken for, on the hand that has it, and nothing else.
void EachPlace(MadeUpCoder& coder) {
	const auto bit = [](PadButton b) { return 1u << static_cast<uint32_t>(b); };
	struct Part {
		const char* place;
		uint32_t    press; // 0: it is none
		uint32_t    part;
	};
	const std::vector<Part> frame = {
	    {"left/input/trigger", 0, PART_TRIGGER}, {"left/input/squeeze", 0, PART_GRIP}, {"left/input/bumper", bit(PadButton::LeftShoulder), PART_BUMPER},
	    {"left/input/thumbstick", bit(PadButton::LeftStick), PART_STICK}, {"left/input/dpad_up", bit(PadButton::Up), PART_UP}, {"left/input/dpad_down", bit(PadButton::Down), PART_DOWN},
	    {"left/input/dpad_left", bit(PadButton::Left), PART_LEFT}, {"left/input/dpad_right", bit(PadButton::Right), PART_RIGHT}, {"left/input/view", bit(PadButton::Back), PART_VIEW},
	    {"right/input/trigger", 0, PART_TRIGGER}, {"right/input/squeeze", 0, PART_GRIP}, {"right/input/bumper", bit(PadButton::RightShoulder), PART_BUMPER},
	    {"right/input/thumbstick", bit(PadButton::RightStick), PART_STICK}, {"right/input/a", bit(PadButton::South), PART_A}, {"right/input/b", bit(PadButton::East), PART_B},
	    {"right/input/x", bit(PadButton::West), PART_X}, {"right/input/y", bit(PadButton::North), PART_Y}, {"right/input/menu", bit(PadButton::Start), PART_MENU}};
	const std::vector<Part> touch = {
	    {"left/input/trigger", 0, PART_TRIGGER}, {"left/input/thumbstick", bit(PadButton::LeftStick), PART_STICK}, {"left/input/x", bit(PadButton::West), PART_X},
	    {"left/input/y", bit(PadButton::North), PART_Y}, {"left/input/thumbrest", 0, PART_THUMB_REST}, {"left/input/menu", bit(PadButton::Start), 0},
	    {"right/input/trigger", 0, PART_TRIGGER}, {"right/input/thumbstick", bit(PadButton::RightStick), PART_STICK}, {"right/input/a", bit(PadButton::South), PART_A},
	    {"right/input/b", bit(PadButton::East), PART_B}, {"right/input/thumbrest", 0, PART_THUMB_REST}};
	for (const char* const kind: {"/interaction_profiles/valve/frame_controller_valve", "/interaction_profiles/oculus/touch_controller", "/interaction_profiles/meta/touch_controller_plus"}) {
		const bool  is_frame = std::string(kind).find("frame") != std::string::npos;
		const auto& parts    = is_frame ? frame : touch;
		Stage       s(coder, {.controllers = kind});
		const auto& hands = s.look.controllers.hands;
		s.headset.Hold(0, Pose {{0, 0, 0, 1}, {-0.2f, 1.3f, -0.3f}});
		s.headset.Hold(1, Pose {{0, 0, 0, 1}, {0.2f, 1.3f, -0.3f}});
		s.Steps(3);
		std::array<uint32_t, 2> has {}, feels {};
		for (const auto& p: parts) {
			const size_t hand = std::string(p.place).starts_with("left") ? 0 : 1;
			has[hand] |= p.press;
			feels[hand] |= p.part;
		}
		const auto grip_is = is_frame ? GripKind::TwoStages : GripKind::Value;
		CHECK(hands[0].has == has[0] && hands[1].has == has[1] && hands[0].feels == feels[0] && hands[1].feels == feels[1] && hands[0].grip_is == grip_is && hands[1].grip_is == grip_is);
		CHECK(s.look.state.aims[0] && s.look.state.aims[1] && s.look.state.aims[1] == hands[1].aim);
		uint32_t   wrong = 0;
		const auto only  = [&](uint32_t held, size_t hand, uint32_t felt) {
			s.Step();
			wrong += s.look.controllers.held != held || hands[hand].felt != felt || hands[1 - hand].felt != 0 ? 1 : 0;
		};
		for (const auto& p: parts) {
			const std::string place = p.place;
			const size_t      hand  = place.starts_with("left") ? 0 : 1;
			if (p.part != 0) {
				s.headset.Set(place + "/touch", 1);
				only(0, hand, p.part);
				s.headset.Set(place + "/touch", 0);
			}
			if (p.press != 0) {
				s.headset.Set(place + "/click", 1);
				only(p.press, hand, 0);
				s.headset.Set(place + "/click", 0);
			}
		}
		CHECK(wrong == 0);
		// The grip: how far, and beyond that.
		s.headset.Set("right/input/squeeze/value", 0.3f);
		s.Step();
		CHECK(Near(hands[1].squeeze, 0.3f) && hands[1].second == 0 && s.look.controllers.held == 0);
		s.headset.Set("right/input/squeeze/value", 0.9f);
		s.headset.Set("right/input/squeeze/click", 1);
		s.Step();
		CHECK(Near(hands[1].squeeze, 0.9f) && hands[1].second == (is_frame ? 1.0f : 0.0f) && hands[0].squeeze == 0 && s.look.controllers.held == (is_frame ? 0 : bit(PadButton::RightShoulder)));
	}
	Stage simple(coder, {.controllers = "/interaction_profiles/khr/simple_controller"});
	simple.headset.Hold(1, Pose {{0, 0, 0, 1}, {0.2f, 1.3f, -0.3f}});
	simple.headset.Set("right/input/select/click", 1);
	simple.Steps(3);
	const auto& hand = simple.look.controllers.hands[1];
	CHECK(hand.trigger == 1 && hand.has == bit(PadButton::Start) && hand.feels == 0 && hand.grip_is == GripKind::Unknown && hand.aim);
}

// The lines of the report that begin with `what`, after a time with this headset.
std::string Told(MadeUpCoder& coder, const MadeUpHeadset::Wish& wish, const std::string& what, const std::function<void(Stage&)>& play) {
	const std::filesystem::path folder = OwnName("headset-tests-told");
	std::filesystem::create_directories(folder);
	ReportFile report;
	CHECK(report.Open(folder));
	{
		Stage s(coder, wish, &report);
		play(s);
	}
	const auto file = report.File();
	report.Close();
	std::ifstream in(file);
	std::string   said;
	for (std::string line; std::getline(in, line);) {
		if (const auto at = line.find(what); at != std::string::npos) {
			said += line.substr(at) + "\n";
		}
	}
	in.close();
	std::filesystem::remove_all(folder);
	return said;
}

size_t Count(const std::string& in, const std::string& what) {
	size_t n = 0;
	for (size_t at = 0; (at = in.find(what, at)) != std::string::npos; at++) {
		n++;
	}
	return n;
}

// The controllers that nobody here has tried: each thing that a player does with one, and what the host is told of it.
struct Done {
	std::vector<std::pair<const char*, float>> places; // what the controller says
	uint32_t                                   held = 0;
	std::array<float, 4>                       sticks = {}; // up is positive
	std::array<uint32_t, 2>                    felt   = {};
};

struct KindOfHands {
	const char*             profile;
	std::array<uint32_t, 2> has;
	std::array<uint32_t, 2> feels;
	GripKind                grip;
	std::vector<Done>       done;
};

const std::vector<KindOfHands>& AllKinds() {
	static constexpr auto bit = [](auto... b) { return (0u | ... | (1u << static_cast<uint32_t>(b))); };
	using enum PadButton;
	const std::vector<Done> sides = {
	    {.places = {{"left/input/thumbstick/click", 1}}, .held = bit(LeftStick)},
	    {.places = {{"right/input/thumbstick/click", 1}}, .held = bit(RightStick)},
	    {.places = {{"left/input/thumbstick/x", 1}, {"left/input/thumbstick/y", -0.5f}}, .sticks = {1, -0.5f, 0, 0}},
	    {.places = {{"right/input/thumbstick/x", -0.5f}, {"right/input/thumbstick/y", 1}}, .sticks = {0, 0, -0.5f, 1}},
	};
	const auto with = [](std::vector<Done> all, const std::vector<Done>& more) {
		all.insert(all.end(), more.begin(), more.end());
		return all;
	};
	const std::vector<Done> letters = with(sides, {
	    {.places = {{"right/input/a/click", 1}}, .held = bit(South)}, {.places = {{"right/input/b/click", 1}}, .held = bit(East)},
	    {.places = {{"left/input/x/click", 1}}, .held = bit(West)}, {.places = {{"left/input/y/click", 1}}, .held = bit(North)},
	    {.places = {{"left/input/squeeze/value", 1}}, .held = bit(LeftShoulder)}, {.places = {{"right/input/squeeze/value", 1}}, .held = bit(RightShoulder)},
	    {.places = {{"left/input/menu/click", 1}}, .held = bit(Start)},
	});
	const std::vector<Done> felt = {
	    {.places = {{"right/input/a/touch", 1}}, .felt = {0, PART_A}}, {.places = {{"right/input/b/touch", 1}}, .felt = {0, PART_B}},
	    {.places = {{"left/input/x/touch", 1}}, .felt = {PART_X, 0}}, {.places = {{"left/input/y/touch", 1}}, .felt = {PART_Y, 0}},
	    {.places = {{"left/input/trigger/touch", 1}}, .felt = {PART_TRIGGER, 0}}, {.places = {{"right/input/thumbstick/touch", 1}}, .felt = {0, PART_STICK}},
	};
	const std::vector<Done> menu = {{.places = {{"right/input/menu/click", 1}}, .held = bit(Start)}};
	const std::vector<Done> pads = { // by where the trackpad is pressed
	    {.places = {{"right/input/trackpad/y", -0.8f}, {"right/input/trackpad/touch", 1}, {"right/input/trackpad/click", 1}}, .held = bit(South), .felt = {0, PART_TRACKPAD}},
	    {.places = {{"right/input/trackpad/y", 0.8f}, {"right/input/trackpad/touch", 1}, {"right/input/trackpad/click", 1}}, .held = bit(East), .felt = {0, PART_TRACKPAD}},
	    {.places = {{"left/input/trackpad/y", -0.8f}, {"left/input/trackpad/touch", 1}, {"left/input/trackpad/click", 1}}, .held = bit(West), .felt = {PART_TRACKPAD, 0}},
	    {.places = {{"left/input/trackpad/y", 0.8f}, {"left/input/trackpad/touch", 1}, {"left/input/trackpad/click", 1}}, .held = bit(North), .felt = {PART_TRACKPAD, 0}},
	    {.places = {{"left/input/squeeze/click", 1}}, .held = bit(LeftShoulder)}, {.places = {{"right/input/squeeze/click", 1}}, .held = bit(RightShoulder)},
	    {.places = {{"left/input/menu/click", 1}}, .held = bit(Start)}, {.places = {{"right/input/menu/click", 1}}, .held = bit(Start)},
	};
	static const std::vector<KindOfHands> ALL = {
	    {"/interaction_profiles/htc/vive_controller", {bit(LeftStick, West, North, Start), bit(RightStick, South, East, Start)}, {PART_TRACKPAD, PART_TRACKPAD}, GripKind::Click, with(pads, {
	        {.places = {{"left/input/trackpad/touch", 1}, {"left/input/trackpad/click", 1}}, .held = bit(LeftStick), .felt = {PART_TRACKPAD, 0}},
	        {.places = {{"right/input/trackpad/touch", 1}, {"right/input/trackpad/click", 1}}, .held = bit(RightStick), .felt = {0, PART_TRACKPAD}},
	        {.places = {{"left/input/trackpad/x", -0.25f}, {"left/input/trackpad/touch", 1}}, .sticks = {-0.5f, 0, 0, 0}, .felt = {PART_TRACKPAD, 0}},
	        {.places = {{"right/input/trackpad/x", 0.9f}, {"right/input/trackpad/touch", 1}}, .sticks = {0, 0, 1, 0}, .felt = {0, PART_TRACKPAD}},
	        {.places = {{"right/input/trackpad/x", 0.9f}}}, // no finger
	    })},
	    {"/interaction_profiles/microsoft/motion_controller", {bit(LeftStick, West, North, Start), bit(RightStick, South, East, Start)}, {PART_TRACKPAD, PART_TRACKPAD}, GripKind::Click, with(with(pads, sides), {
	        {.places = {{"right/input/trackpad/x", 0.9f}, {"right/input/trackpad/touch", 1}}, .felt = {0, PART_TRACKPAD}},
	    })},
	    {"/interaction_profiles/valve/index_controller", {bit(LeftStick, West, North, Start), bit(RightStick, South, East, Start)},
	     {PART_TRIGGER | PART_STICK | PART_X | PART_Y | PART_TRACKPAD | PART_GRIP, PART_TRIGGER | PART_STICK | PART_A | PART_B | PART_TRACKPAD | PART_GRIP}, GripKind::Value, with(sides, {
	        {.places = {{"right/input/a/click", 1}}, .held = bit(South)}, {.places = {{"right/input/b/click", 1}}, .held = bit(East)},
	        {.places = {{"left/input/a/click", 1}}, .held = bit(West)}, {.places = {{"left/input/b/click", 1}}, .held = bit(North)},
	        {.places = {{"left/input/a/touch", 1}}, .felt = {PART_X, 0}}, {.places = {{"right/input/b/touch", 1}}, .felt = {0, PART_B}},
	        {.places = {{"left/input/trackpad/force", 0.7f}, {"left/input/trackpad/touch", 1}}, .held = bit(Start), .felt = {PART_TRACKPAD, 0}},
	        {.places = {{"right/input/trackpad/force", 0.7f}, {"right/input/trackpad/y", 0.9f}, {"right/input/trackpad/touch", 1}}, .held = bit(Start), .felt = {0, PART_TRACKPAD}},
	        {.places = {{"right/input/trackpad/force", 0.3f}, {"right/input/trackpad/touch", 1}}, .felt = {0, PART_TRACKPAD}},
	        {.places = {{"left/input/squeeze/value", 1}}, .felt = {PART_GRIP, 0}}, // the hand is around it, and pulls nothing
	        {.places = {{"left/input/squeeze/value", 1}, {"left/input/squeeze/force", 0.6f}}, .held = bit(LeftShoulder), .felt = {PART_GRIP, 0}},
	        {.places = {{"right/input/squeeze/value", 1}, {"right/input/squeeze/force", 0.6f}}, .held = bit(RightShoulder), .felt = {0, PART_GRIP}},
	        {.places = {{"right/input/squeeze/force", 0.45f}}},
	        {.places = {{"right/input/squeeze/value", 0.45f}}},
	    })},
	    {"/interaction_profiles/hp/mixed_reality_controller", {bit(LeftStick, West, North, Start), bit(RightStick, South, East, Start)}, {0, 0}, GripKind::Value, with(letters, menu)},
	    {"/interaction_profiles/bytedance/pico_neo3_controller", {bit(LeftStick, West, North, Start), bit(RightStick, South, East, Start)},
	     {PART_TRIGGER | PART_STICK | PART_X | PART_Y, PART_TRIGGER | PART_STICK | PART_A | PART_B}, GripKind::Value, with(with(letters, felt), menu)},
	    {"/interaction_profiles/bytedance/pico4_controller", {bit(LeftStick, West, North, Start), bit(RightStick, South, East)},
	     {PART_TRIGGER | PART_STICK | PART_X | PART_Y, PART_TRIGGER | PART_STICK | PART_A | PART_B}, GripKind::Value, with(letters, felt)},
	    {"/interaction_profiles/bytedance/pico_ultra_controller_bd", {bit(LeftStick, West, North, Start), bit(RightStick, South, East)},
	     {PART_TRIGGER | PART_STICK | PART_X | PART_Y, PART_TRIGGER | PART_STICK | PART_A | PART_B}, GripKind::Value, with(letters, felt)},
	};
	return ALL;
}

// A headset whose controllers are taken as the app takes them, up to what goes to the host.
struct ToHost {
	Stage                  s;
	MadeUpPadsLink         link;
	ControllerPad          pad {2};
	std::vector<PageEvent> events;

	explicit ToHost(MadeUpCoder& coder, const MadeUpHeadset::Wish& wish): s(coder, wish) {
		s.headset.Head(Upright(0, {0, 1.6f, 0}));
		s.headset.Hold(0, Pose {{0, 0, 0, 1}, {-0.2f, 1.6f, -0.3f}});
		s.headset.Hold(1, Pose {{0, 0, 0, 1}, {0.2f, 1.6f, -0.3f}});
		link.Connect();
		for (int i = 0; i < 3; i++) {
			Take();
		}
	}
	const PadState& Take() {
		s.Step();
		events.clear();
		pad.Take(s.look.controllers, s.look.focused, {.centre = {{0, 0, 0, 1}, {0, 0, -2.4f}}, .width = 3, .height = 1.7f}, NowUs(), events);
		pad.Serve(link);
		return m_state = link.Of(2).states.empty() ? PadState {} : link.Of(2).states.back();
	}
	const PadState& Take(const std::vector<std::pair<const char*, float>>& places, bool on = true) {
		for (const auto& [place, value]: places) {
			s.headset.Set(place, on ? value : 0);
		}
		return Take();
	}
	[[nodiscard]] bool Has(PageEvent::Kind kind) const {
		return std::ranges::any_of(events, [&](const PageEvent& e) { return e.kind == kind; });
	}

private:
	PadState m_state;
};

void Kinds(MadeUpCoder& coder) {
	const auto bit   = [](PadButton b) { return 1u << static_cast<uint32_t>(b); };
	const auto sent  = [](float x) { return static_cast<int>(std::lround(x * 32767)); };
	const auto close = [](int a, int b) { return std::abs(a - b) <= 2; };
	for (const auto& kind: AllKinds()) {
		ToHost t(coder, {.controllers = kind.profile});
		t.pad.ToTitle(true);
		t.Take();
		const auto about = t.link.Of(2).description.value_or(PadDescription {});
		CHECK(about.profile.data() == std::string(kind.profile) && about.hand_buttons == kind.has && about.hand_feels == kind.feels && about.hand_grips[0] == kind.grip && about.hand_grips[1] == kind.grip);
		CHECK(t.s.look.state.aims[0] && t.s.look.state.aims[1]);
		// Everything that a title asks for is there, but for the cross and Share, which are made of others.
		const uint32_t all = about.hand_buttons[0] | about.hand_buttons[1];
		for (const PadButton b: {PadButton::South, PadButton::East, PadButton::West, PadButton::North, PadButton::LeftStick, PadButton::RightStick, PadButton::Start}) {
			CHECK((all & bit(b)) != 0);
		}
		for (const auto& done: kind.done) {
			t.Take(done.places);
			if (std::ranges::any_of(done.sticks, [](float x) { return x != 0; })) { // a thumb that steers stays a moment
				Sleeper().Until(NowUs() + 110000);
				t.s.headset.PassOver(12);
			}
			const auto& is    = t.Take();
			const bool  right = is.held == done.held && is.felt == done.felt && close(is.sticks[0], sent(done.sticks[0])) && close(is.sticks[1], -sent(done.sticks[1])) &&
			                   close(is.sticks[2], sent(done.sticks[2])) && close(is.sticks[3], -sent(done.sticks[3]));
			if (!right) {
				std::printf("%s, %s: held %x, felt %x %x, sticks %d %d %d %d\n", kind.profile, done.places[0].first, is.held, is.felt[0], is.felt[1], is.sticks[0], is.sticks[1], is.sticks[2], is.sticks[3]);
				CHECK(false);
			}
			const auto& then = t.Take(done.places, false);
			CHECK(then.held == 0 && (then.felt == std::array<uint32_t, 2> {}) && then.sticks == PadState {}.sticks);
		}
		CHECK(t.Take({{"left/input/trigger/value", 0.5f}}).triggers[0] > 16000);
		t.Take({{"left/input/trigger/value", 0}});

		// What is made of the menu button, with this kind's own hands: Share, the emulator's menu, and the app's panel.
		const auto places = [&](uint32_t held) {
			return std::ranges::find_if(kind.done, [&](const Done& d) { return d.held == held; })->places;
		};
		const auto  menu   = places(bit(PadButton::Start));
		CHECK(std::string(menu[0].first).starts_with("left")); // the other thumb has the right stick
		t.Take(places(bit(PadButton::RightStick)));
		CHECK(t.Take(menu).held == (bit(PadButton::Back) | bit(PadButton::RightStick)));
		t.Take(menu, false);
		t.Take(places(bit(PadButton::RightStick)), false);
		t.Take(places(bit(PadButton::LeftShoulder)));
		t.Take(places(bit(PadButton::RightShoulder)));
		t.Take(menu);
		CHECK(t.pad.TakeChord());
		t.Take(menu, false);
		t.Take(places(bit(PadButton::LeftShoulder)), false);
		t.Take(places(bit(PadButton::RightShoulder)), false);
		// The emulator's menu takes the left stick's press and Menu, which one thumb cannot do on one hand.
		const auto by_right = std::ranges::find_if(kind.done, [&](const Done& d) { return d.held == bit(PadButton::Start) && std::string(d.places[0].first).starts_with("right"); });
		const auto by_other = by_right != kind.done.end() ? by_right->places : menu;
		t.Take(places(bit(PadButton::LeftStick)));
		CHECK((t.Take(by_other).held & (bit(PadButton::LeftStick) | bit(PadButton::Start))) == (bit(PadButton::LeftStick) | bit(PadButton::Start)));
		t.Take(by_other, false);
		CHECK(t.Take(places(bit(PadButton::LeftStick)), false).held == 0);

		// The app's own pages: point, press, back and scroll.
		t.pad.ToTitle(false);
		t.Take();
		CHECK(t.Has(PageEvent::Kind::Point) && t.pad.Pointing());
		t.Take({{"right/input/trigger/value", 1}});
		CHECK(t.Has(PageEvent::Kind::PointerPress));
		t.Take({{"right/input/trigger/value", 0}});
		t.Take(places(bit(PadButton::South)));
		CHECK(t.Has(PageEvent::Kind::Press));
		t.Take(places(bit(PadButton::South)), false);
		t.Take(places(bit(PadButton::East)));
		CHECK(t.Has(PageEvent::Kind::Back));
		t.Take(places(bit(PadButton::East)), false);
		const bool wand = std::string(kind.profile).find("vive") != std::string::npos;
		t.s.headset.Set("right/input/trackpad/touch", wand ? 1 : 0);
		t.s.headset.Finger(1, 0, wand ? 0.1f : 0);
		if (wand) { // the thumb comes down, and slides
			t.Take();
			t.s.headset.Finger(1, 0, 0.4f);
		}
		t.s.headset.Stick(1, 0, wand ? 0 : 0.9f);
		bool scrolls = false;
		for (int i = 0; i < 20 && !scrolls; i++) {
			t.Take();
			scrolls = t.Has(PageEvent::Kind::ScrollSpeed);
		}
		CHECK(scrolls);

		// It shakes, at a frequency where these motors want one.
		t.s.headset.TakeShakes();
		CHECK(t.s.screen->Look(t.s.look, t.s.error));
		t.s.screen->Shake({1, 1});
		CHECK(t.s.screen->Draw(true, nullptr, t.s.error));
		const auto shakes = t.s.headset.TakeShakes();
		CHECK(shakes.size() == 2 && shakes[0].hand != shakes[1].hand && shakes[0].strength > 0);
		CHECK(std::ranges::all_of(shakes, [&](const auto& shake) { return shake.hz == (std::string(kind.profile).find("index") != std::string::npos ? 170.0f : 0.0f); }));
	}
}

// PS VR2 Sense, whose buttons come under Touch's names and without its menu; others in the hands from one moment to the next; and a runtime that has none of all this.
void OtherHands(MadeUpCoder& coder) {
	const auto        bit   = [](PadButton b) { return 1u << static_cast<uint32_t>(b); };
	const std::string touch = "/interaction_profiles/oculus/touch_controller";
	const std::string wand  = "/interaction_profiles/htc/vive_controller";
	const std::string mixed = "/interaction_profiles/microsoft/motion_controller";
	for (const char* const headset: {"playstation_vr2", "Made-up headset"}) {
		const bool sense = std::string(headset) == "playstation_vr2";
		const auto said  = Told(coder, {.called = headset, .controllers = touch}, "controllers: ", [&](Stage& s) {
			s.headset.Hold(0, Pose {{0, 0, 0, 1}, {-0.2f, 1.6f, -0.3f}});
			s.headset.Hold(1, Pose {{0, 0, 0, 1}, {0.2f, 1.6f, -0.3f}});
			s.headset.Set("left/input/y/click", 1);
			s.headset.Set("left/input/squeeze/value", 1);
			s.Steps(3);
			CHECK(s.look.controllers.held == (bit(PadButton::North) | bit(PadButton::LeftShoulder)) && s.look.controllers.shapes == sense && s.look.controllers.profile == touch);
			CHECK(s.screen->Look(s.look, s.error));
			s.screen->Shake({1, 0});
			CHECK(s.screen->Draw(true, nullptr, s.error));
			const auto shakes = s.headset.TakeShakes();
			CHECK(!shakes.empty() && shakes[0].hz == (sense ? 170.0f : 0.0f));
		});
		CHECK(said == (sense ? "controllers: " + touch + ": PS VR2 Sense controllers, which come as Touch\n" : ""));
	}
	// SteamVR's Touch, which is a Quest's or a Pico's: no menu button is known to come from it. As soon as one does the sticks are only sticks, until other controllers are in the hands. Elsewhere, and
	// with the kinds that have one there, they always are.
	const std::string plus  = "/interaction_profiles/meta/touch_controller_plus";
	const std::string index = "/interaction_profiles/valve/index_controller";
	struct Way {
		const char* headset;
		const char* software;
		std::string profile;
		bool        stands_in;
	};
	for (const auto& way: {Way {"Made-up headset", "SteamVR/OpenXR", touch, true}, Way {"Made-up headset", "SteamVR/OpenXR", plus, true}, Way {"playstation_vr2", "SteamVR/OpenXR", touch, true},
	                       Way {"SteamVR", "Made-up runtime", touch, false}, Way {"Made-up headset", "Made-up runtime", plus, false}, Way {"Made-up headset", "SteamVR/OpenXR", index, false}}) {
		ToHost     t(coder, {.called = way.headset, .software = way.software, .controllers = way.profile});
		const auto both = [&] {
			t.Take({{"left/input/thumbstick/click", 1}});
			const uint32_t is = t.Take({{"right/input/thumbstick/click", 1}}).held;
			t.Take({{"left/input/thumbstick/click", 0}, {"right/input/thumbstick/click", 0}});
			return is;
		};
		constexpr uint32_t ONLY_STICKS = 1u << static_cast<uint32_t>(PadButton::LeftStick) | 1u << static_cast<uint32_t>(PadButton::RightStick);
		t.pad.ToTitle(true);
		t.Take();
		CHECK(both() == (way.stands_in ? bit(PadButton::Start) : ONLY_STICKS));
		if (!way.stands_in) {
			continue;
		}
		CHECK(t.Take({{"left/input/menu/click", 1}}).held == bit(PadButton::Start) && !t.s.look.controllers.no_menu);
		t.Take({{"left/input/menu/click", 0}});
		CHECK(both() == ONLY_STICKS);
		t.s.headset.Controllers(index);
		t.Take();
		CHECK(both() == ONLY_STICKS);
		t.s.headset.Controllers(way.profile);
		t.Take();
		CHECK(both() == bit(PadButton::Start));
	}
	const auto said = Told(coder, {.controllers = touch}, "controllers: ", [&](Stage& s) {
		ControllersNow& now = s.look.controllers;
		s.headset.Hold(0, Pose {{0, 0, 0, 1}, {-0.2f, 1.6f, -0.3f}});
		s.headset.Hold(1, Pose {{0, 0, 0, 1}, {0.2f, 1.6f, -0.3f}});
		s.headset.Set("right/input/a/click", 1);
		s.headset.Set("right/input/trackpad/click", 1);
		s.headset.Set("right/input/trackpad/touch", 1);
		s.headset.Finger(1, 0, 0.8f);
		s.Steps(3);
		CHECK(now.profile == touch && now.held == bit(PadButton::South) && now.hands[1].grip_is == GripKind::Value);
		// Wands: the same place under the thumb is something else from the first look on, and nothing of the old ones is left.
		s.headset.Controllers(wand);
		s.Step();
		CHECK(now.profile == wand && now.held == bit(PadButton::East) && now.hands[1].grip_is == GripKind::Click && now.hands[1].feels == PART_TRACKPAD);
		s.headset.Finger(1, 0, -0.8f);
		s.Step();
		CHECK(now.held == bit(PadButton::East)); // it slides
		// Others again, during that press. It is a new one for them.
		s.headset.Controllers(mixed);
		s.Step();
		CHECK(now.profile == mixed && now.held == bit(PadButton::South));
		s.headset.Finger(1, 0, 0.8f);
		s.Step();
		CHECK(now.held == bit(PadButton::South));
		// The headset's own menu, and back: a new press as well.
		s.headset.OwnMenu(true);
		s.Steps(2);
		CHECK(now.held == 0);
		s.headset.OwnMenu(false);
		s.Steps(3);
		CHECK(now.held == bit(PadButton::East));
		// Switched off and on.
		s.headset.Finger(1, 0, -0.8f);
		s.headset.Hold(1, std::nullopt);
		s.Step();
		CHECK(now.held == 0);
		s.headset.Hold(1, Pose {{0, 0, 0, 1}, {0.2f, 1.6f, -0.3f}});
		s.Steps(2);
		CHECK(now.held == bit(PadButton::South));
		s.headset.Controllers(touch);
		s.Step();
		CHECK(now.profile == touch && now.held == bit(PadButton::South) && now.hands[1].grip_is == GripKind::Value && (now.hands[1].feels & PART_TRACKPAD) == 0);
	});
	CHECK(said == "controllers: " + wand + ": Vive wands\ncontrollers: " + mixed + ": Windows Mixed Reality controllers\n");
	{ // Another kind in each hand: each goes by its own.
		ToHost two(coder, {.controllers = touch});
		two.s.headset.Controllers("/interaction_profiles/valve/index_controller", wand);
		two.pad.ToTitle(true);
		two.Take();
		const auto about = two.link.Of(2).description.value_or(PadDescription {});
		CHECK((about.hand_grips == std::array {GripKind::Click, GripKind::Value}) && about.hand_feels[0] == PART_TRACKPAD && (about.hand_feels[1] & PART_GRIP) != 0);
		CHECK(two.Take({{"left/input/trackpad/y", -0.8f}, {"left/input/trackpad/click", 1}}).held == bit(PadButton::West));
		two.Take({{"left/input/trackpad/click", 1}}, false);
		CHECK(two.Take({{"right/input/trackpad/y", -0.8f}, {"right/input/trackpad/force", 0.7f}}).held == bit(PadButton::Start));
		two.Take({{"right/input/trackpad/force", 1}}, false);
		// The grip that tells how hard, and the hand around it, are not let go just below their marks.
		const auto grip = [&](float how) {
			const auto& is = two.Take({{"right/input/squeeze/force", how}, {"right/input/squeeze/value", how}});
			CHECK(is.IsHeld(PadButton::RightShoulder) == ((is.felt[1] & PART_GRIP) != 0));
			return is.IsHeld(PadButton::RightShoulder);
		};
		CHECK(!grip(0.45f) && grip(0.55f) && grip(0.45f) && !grip(0.35f) && !grip(0.45f));
	}
	// A trackpad that tells no finger: where the finger is tells it.
	ToHost t(coder, {.knows_not = {"/touch"}, .controllers = wand});
	t.pad.ToTitle(true);
	t.Take();
	t.Take({{"left/input/trackpad/x", 0.01f}});
	CHECK(t.Take({{"left/input/trackpad/x", 0.25f}}).sticks[0] > 16000 && t.Take({{"left/input/trackpad/y", 0.8f}, {"left/input/trackpad/click", 1}}).IsHeld(PadButton::North));
}

// The player goes to the window and comes back, and it is one session all the time: it is asked once what it can show, HDR comes back with the pictures, in the light and the colours that were
// chosen, and what the headset has refused in it stays refused.
void HdrAndTheWindow(MadeUpCoder& coder) {
	const std::vector<int> PQ   = {XR_COLOR_SPACE_SRGB_NONLINEAR_SONY, XR_COLOR_SPACE_BT2020_PQ_SONY};
	const auto             away = [](Stage& s) {
		bool worn = false;
		for (int i = 0; i < 3; i++) {
			CHECK(s.screen->Rest(worn) && worn);
		}
		CHECK(s.screen->Begin(nullptr, s.feed, s.error) && s.headset.Sessions() == 1);
		s.Steps(3);
	};
	const auto red = [](Stage& s) {
		ShowFields(s, true);
		return s.headset.Nits(0, 0.625f, 0.5f);
	};
	auto said = Told(coder, {.spaces = PQ}, "HDR: ", [&](Stage& s) {
		s.Steps(3);
		const auto plain = red(s);
		s.screen->Set({.panel = true, .brightness = 5});
		s.Steps(2);
		const auto before = red(s);
		away(s);
		const auto after = red(s);
		CHECK(plain && before && after && s.screen->Can().hdr);
		if (plain && before && after) {
			const auto same = [&](size_t i) { return std::abs((*after)[i] - (*before)[i]) <= (*before)[i] * 0.02f + 0.1f; }; // (it is dithered)
			CHECK(same(0) && same(1) && same(2) && (*before)[0] > (*plain)[0] * 2);
			std::printf("red in HDR: %.1f nits; in the panel's colours and brighter %.1f, and after a while at the window %.1f\n", (*plain)[0], (*before)[0], (*after)[0]);
		}
	});
	CHECK(Count(said, "the headset takes images of kind") == 1 && Count(said, "the title is shown") == 1);
	said = Told(coder, {.spaces = PQ, .refuses_spaces = true}, "HDR: ", [&](Stage& s) {
		s.Steps(3);
		CHECK(!red(s) && s.screen->Figures().hdr_refused);
		away(s);
		CHECK(!red(s) && s.screen->Figures().hdr_refused && !s.screen->Can().hdr);
	});
	CHECK(Count(said, "refused it") == 1);
}

// What the runtime does stands in the report: each step that a player is asked for.
void RuntimeTold(MadeUpCoder& coder) {
	const Pose                     left    = {{0, 0, 0, 1}, {-0.2f, 1.3f, -0.3f}};
	const Pose                     right   = {{0, 0, 0, 1}, {0.2f, 1.3f, -0.3f}};
	const auto                     began   = NowUs();
	const auto                     rest    = [](uint64_t us) {
		Sleeper sleeper;
		sleeper.Until(NowUs() + us);
	};
	auto said = Told(coder, {.stops = true}, "runtime: ", [&](Stage& s) {
		s.headset.Hold(0, left);
		s.headset.Hold(1, right);
		s.Steps(20, false);
		CHECK(s.headset.RoomAsked() == 1 && s.look.state.hands[1] && s.screen->Can().room == (RoomSize {3000, 2500}));
		// A controller is covered: guessed for a while, then only how it is turned is known, then nothing, and it is there all the time.
		s.headset.Flags(1, PLACED | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT);
		s.Steps(2, false);
		CHECK(s.look.state.hands[1] && s.look.controllers.hands[1].there && s.look.state.hands_are == (std::array {HandIs::Seen, HandIs::Guessed}));
		rest(60000);
		s.headset.Flags(1, TURNED | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT);
		s.Steps(2, false);
		s.headset.Flags(1, 0);
		s.Steps(2, false);
		CHECK(!s.look.state.hands[1] && s.look.controllers.hands[1].there && s.look.state.hands_are == (std::array {HandIs::Seen, HandIs::Unseen}));
		s.headset.Flags(1, std::nullopt);
		s.Steps(2, false);
		s.headset.Flags(1, PLACED);
		s.Steps(2, false);
		s.headset.Flags(1, PLACED | TRACKED);
		s.Steps(2, false);
		s.headset.Hold(1, std::nullopt); // it is switched off
		s.Steps(2, false);
		CHECK(s.look.state.hands_are == (std::array {HandIs::Seen, HandIs::Missing}) && !s.look.covered);
		s.headset.OwnMenu(true);
		s.Steps(2, false);
		CHECK(!s.look.state.hands_are && !s.look.covered); // (nobody can say now; and it may be over in a moment)
		CHECK(s.headset.RoomAsked() == 1);
		s.headset.OwnMenu(false);
		s.Steps(20, false);
		CHECK(s.headset.RoomAsked() == 2);
		s.headset.RoomIs(2, 1.5f); // another room, from a time on
		s.headset.SpaceMoves(XR_REFERENCE_SPACE_TYPE_STAGE, Upright(1.5707963f, {1, 0, 0.5f}), 5 * SECOND_US);
		s.Steps(2, false);
		CHECK(s.headset.RoomAsked() == 2);
		s.headset.PassOver(1000); // it is that time
		s.Steps(20, false);
		CHECK(s.headset.RoomAsked() == 3 && s.screen->Can().room == (RoomSize {2000, 1500}));
		s.headset.RoomIs(0, 0);
		s.headset.SpaceMoves(XR_REFERENCE_SPACE_TYPE_LOCAL, std::nullopt, 0);
		s.Steps(2, false);
		s.headset.TakeOff();
		s.Steps(2, false);
	});
	std::printf("%s", said.c_str());
	const auto has = [&](const char* line) { return Count(said, std::string("runtime: ") + line) == 1; };
	CHECK(has("session: IDLE, READY, SYNCHRONIZED, VISIBLE, FOCUSED\n") && has("presence: yes; pictures: shown; the app takes it for: worn\n"));
	CHECK(has("head: orientation valid and tracked; position valid and tracked; no speeds\n"));
	CHECK(has("both hands: profile /interaction_profiles/valve/frame_controller_valve\n"));
	CHECK(has("right hand: grip active; orientation valid and tracked; position valid; no speeds\n"));
	CHECK(has("right hand: grip active; orientation valid and tracked; position not valid (it was for 0.") && !has("right hand: grip active; orientation valid and tracked; position not valid (it was for 0.00"));
	CHECK(has("right hand: grip active; orientation not valid (both went at once); position not valid; no speeds\n"));
	CHECK(has("right hand: grip active; orientation valid and tracked (again after 0."));
	CHECK(has("right hand: grip not active; orientation not valid (both went at once); position not valid (both went at once); no speeds\n") && has("right hand: no profile\n"));
	CHECK(has("session: VISIBLE\n") && has("left hand: grip not asked, without focus; ") && has("session: FOCUSED\n"));
	CHECK(has("room: XR_RESULT_0, 3.00 x 2.50 m\n") && has("STAGE changes in ") && Count(said, ", with a pose: 1.00 0.00 0.50 m from before, turned by 90 degrees\n") == 1);
	CHECK(has("room: XR_RESULT_0, 2.00 x 1.50 m\n") && has("LOCAL changes at once, without a pose\n") && has("room: XR_RESULT_7, 0.00 x 0.00 m\n"));
	CHECK(has("session: VISIBLE, SYNCHRONIZED, STOPPING, IDLE\n") && has("presence: no; pictures: not shown; the app takes it for: not worn\n") && has("session: ended by this app\n"));

	// One flag that flickers.
	said = Told(coder, {}, "runtime: right hand: grip", [&](Stage& s) {
		s.headset.Hold(1, right);
		for (int i = 0; i < 301; i++) {
			s.headset.Flags(1, i % 2 == 0 ? PLACED : TURNED);
			s.Step(false);
		}
	});
	CHECK(Count(said, "\n") == 11 && said.ends_with(" 290 changes before this were left out)\n"));

	// The speeds, in time that goes by faster than ours: right for the head, not said for one hand, in the wrong axes for the other. They are told once.
	said = Told(coder, {}, "runtime: ", [&](Stage& s) {
		double     began_at = 0;
		const auto waved    = [&](double at) {
			began_at = began_at == 0 ? at : began_at;
			return Waved(1 + at - began_at);
		};
		s.headset.Moves(MadeUpHeadset::HEAD, waved);
		s.headset.Moves(0, [&](double at) {
			auto now  = waved(at);
			now.gives = XR_SPACE_VELOCITY_ANGULAR_VALID_BIT;
			return now;
		});
		s.headset.Moves(1, [&](double at) {
			auto now    = waved(at);
			now.speed   = Turned(Inverse(now.pose).orientation, now.speed);
			now.turning = {};
			now.as_is   = true;
			return now;
		});
		for (uint32_t i = 0; i < 400; i++) {
			s.headset.PassOver(3 * i);
			s.Step(false);
		}
		s.screen->End(); // before what moves is gone
	});
	std::printf("%s", said.c_str());
	CHECK(has("head: orientation valid and tracked; position valid and tracked; both speeds\n") && has("left hand: grip active; orientation valid and tracked; position valid and tracked; turning speed, no speed\n"));
	CHECK(Count(said, "head: the speed agrees with the change of place") == 1 && Count(said, "the turning speed agrees with the change of place") == 2);
	CHECK(has("right hand: the speed is in its own axes") && has("right hand: the turning speed is valid but zero") && has("left hand: the turning speed agrees ") && has("left hand: the ")); // and none of the speed that is not given

	// One that has none of all that: it plays as ever.
	said = Told(coder, {.knows_worn = false, .knows_room = false, .knows_bounds = false, .knows_speeds = false}, "runtime: ", [&](Stage& s) {
		s.headset.Hold(1, right);
		s.Steps(5, false);
		CHECK(s.look.state.worn && s.look.state.head && s.look.state.hands[1] && s.look.focused && !s.screen->Can().room.Is());
	});
	std::printf("%s", said.c_str());
	CHECK(has("room: this runtime has no call for its size\n") && has("speeds: not to be had, the call fails with -1 when it is asked for them\n") && has("presence: not told by this runtime; pictures: shown; the app takes it for: worn\n"));
	std::printf("what the runtime does: %.2f s\n", static_cast<double>(NowUs() - began) / 1e6);
}

// A runtime that does not know all of the places: what it can be without goes, the rest stays, and the report says so.
void Refusals(MadeUpCoder& coder) {
	const auto run = [&](const MadeUpHeadset::Wish& wish, const std::function<void(Stage&, const ControllersNow::Hand&)>& look) {
		return Told(coder, wish, "controllers: ", [&](Stage& s) {
			s.headset.Hold(1, Pose {{0, 0, 0, 1}, {0.2f, 1.3f, -0.3f}});
			s.headset.Set("right/input/a/click", 1);
			s.headset.Set("right/input/a/touch", 1);
			s.Steps(3);
			look(s, s.look.controllers.hands[1]);
		});
	};
	const auto south  = 1u << static_cast<uint32_t>(PadButton::South);
	const auto right  = [&](const Stage& s, const ControllersNow::Hand& hand) { return hand.there && s.look.controllers.held == south && (hand.has & south) != 0; };
	const auto nobody = run({}, [&](Stage& s, const auto& hand) { CHECK(right(s, hand) && hand.felt == PART_A && hand.aim && hand.grip_is == GripKind::TwoStages); });
	CHECK(nobody.empty()); // nothing was refused, nothing is said
	for (const auto& [place, refusals]: {std::pair {"/touch", 9}, std::pair {"/squeeze/click", 3}, std::pair {"/menu/touch", 1}}) { // (of how many kinds)
		const auto said = run({.knows_not = {place}}, [&](Stage& s, const auto& hand) { CHECK(right(s, hand) && hand.feels == 0 && hand.felt == 0 && hand.aim && hand.grip_is == GripKind::Value); });
		CHECK(said.find("frame_controller_valve: all places: XR_RESULT_-22; without touch and the grip's second stage: taken\n") != std::string::npos);
		CHECK(Count(said, "\n") == static_cast<size_t>(refusals));
	}
	auto said = run({.knows_not = {"/aim/pose"}}, [&](Stage& s, const auto& hand) { CHECK(right(s, hand) && hand.felt == PART_A && !hand.aim && hand.grip && hand.grip_is == GripKind::TwoStages); });
	CHECK(Count(said, "without aim: taken\n") == HAND_PROFILES.size() && Count(said, "simple_controller: all places: XR_RESULT_-22; without aim: taken\n") == 1);
	said = run({.knows_not = {"/aim/pose", "/touch"}}, [&](Stage& s, const auto& hand) { CHECK(right(s, hand) && hand.feels == 0 && !hand.aim && hand.grip_is == GripKind::Value); });
	CHECK(Count(said, "without all of these: taken\n") == 9);
	said = run({.knows_not = {"/a/click"}}, [&](Stage& s, const auto&) { CHECK(s.look.controllers.held == 0); }); // nothing helps there
	CHECK(Count(said, "it is not used\n") == 8);
	// One that has never heard of the Steam Frame's is not asked for them.
	said = run({.has_not = {FRAME_CONTROLLERS}, .controllers = "/interaction_profiles/oculus/touch_controller"}, [&](Stage& s, const auto& hand) { CHECK(right(s, hand) && hand.felt == PART_A && hand.aim); });
	CHECK(said.empty());
	// Nor for any others that need an extension which it lacks, and the rest is as ever.
	said = run({.has_not = {FRAME_CONTROLLERS, XR_META_TOUCH_CONTROLLER_PLUS_EXTENSION_NAME, XR_EXT_HP_MIXED_REALITY_CONTROLLER_EXTENSION_NAME, XR_BD_CONTROLLER_INTERACTION_EXTENSION_NAME,
	                        XR_BD_ULTRA_CONTROLLER_INTERACTION_EXTENSION_NAME}, .controllers = "/interaction_profiles/oculus/touch_controller"},
	           [&](Stage& s, const auto& hand) { CHECK(right(s, hand) && hand.felt == PART_A); });
	CHECK(said.empty());
	// One kind that is refused whole, and one for a place of its own, take no other with them.
	said = run({.knows_no_kind = {"/interaction_profiles/valve/index_controller"}, .knows_not = {"/trackpad/click"}}, [&](Stage& s, const auto& hand) { CHECK(right(s, hand) && hand.felt == PART_A); });
	CHECK(Count(said, "it is not used\n") == 3 && Count(said, "index_controller: all places: XR_RESULT_-22; ") == 1 && Count(said, "vive_controller: ") == 1 && Count(said, "microsoft/motion_controller: ") == 1);
	// What the grip tells, once for a kind.
	said = run({}, [&](Stage& s, const auto&) {
		for (int again = 0; again < 2; again++) {
			s.headset.Set("right/input/squeeze/touch", 1);
			s.headset.Set("right/input/squeeze/value", 0.25f);
			s.Steps(310, false);
			s.headset.Set("right/input/squeeze/value", 0.75f);
			s.headset.Set("right/input/squeeze/click", 1);
			s.Steps(2, false);
			s.headset.Set("right/input/squeeze/value", 0.5f);
			s.headset.Set("right/input/squeeze/click", 0);
			s.Steps(2, false);
		}
	});
	std::printf("%s", said.c_str());
	CHECK(Count(said, "\n") == 1 && Count(said, "frame_controller_valve, the right grip: a finger was felt from 0.25 on;") == 1 && Count(said, "pressed at 0.75 and let go at 0.50\n") == 1);
}

// ---- The whole app in it

void MakeSecret(SessionSecret& secret) {
	std::array<uint8_t, 32> bytes {};
	std::string             text;
	for (size_t i = 0; i < bytes.size(); i++) {
		bytes[i] = static_cast<uint8_t>(i * 41 + (NowUs() >> (i % 8)));
		std::array<char, 3> two;
		std::snprintf(two.data(), two.size(), "%02x", bytes[i]);
		text += two.data();
	}
	std::filesystem::remove(SECRET_FILE);
	CHECK(SDL_SaveFile(SECRET_FILE.c_str(), text.data(), text.size()));
	std::filesystem::permissions(SECRET_FILE, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
	Error error;
	CHECK(secret.Set(bytes, error));
}

bool ReadOptions(std::span<const char* const> words, Options& options) {
	return KytyLink::ReadOptions(static_cast<int>(words.size()), words.data(), options);
}

Options Hidden(const std::string& address, const std::string& secret, Face face) {
	Options o;
	o.connect = address;
	o.secret  = secret;
	o.hidden  = true;
	o.face    = face;
	return o;
}

constexpr MadeUpVideo EYES = {.width = 512, .height = 448, .eyes = true, .columns = 700, .rows = 600, .marks = false};
constexpr MadeUpVideo FLAT = {.width = 1280, .height = 720, .marks = false};

// The app in the headset, and beside it a host whose title draws what the headset tells it to. All in one thread.
class Whole {
public:
	MadeUpHeadset headset;
	AppWindow     app {MadeUpHeadset::Way()};
	HostSession   host;
	HostHeadset   told; // what the host knows of the headset
	HostPad       pad;
	Error         error;
	bool          goes_on = true;
	bool          sends   = false;
	bool          flat    = false;
	PadEffects    effects;
	bool          covered   = false; // as the host was told last,
	uint32_t      coverings = 0;     // and how often it came

	Whole(MadeUpCoder& coder, const SessionSecret& secret, const MadeUpHeadset::Wish& wish = {}, HostPairing* pairing = nullptr): headset(wish) {
		HostSettings settings;
		settings.doors[0] = Address::Loopback(Family::V4, 0);
		settings.secret   = secret;
		settings.pairing  = pairing;
		CHECK(coder.Make(EYES, 30, MUCH, m_eyes) && coder.Make(FLAT, 30, MUCH, m_flat));
		CHECK(host.Begin(settings, Gives(), error));
		headset.Head(Upright(0, {0, 1.6f, 0}));
		for (size_t i = 0; i < 2; i++) {
			headset.Hold(i, Pose {{0, 0, 0, 1}, {i == 0 ? -0.2f : 0.2f, 1.3f, -0.3f}});
		}
	}
	~Whole() {
		app.End();
		host.End();
		CHECK(headset.Broken().empty());
	}
	[[nodiscard]] HostOffer Gives() const {
		HostOffer offer {.width = 1280, .height = 720, .picture_bytes = 2000000, .sound = SoundFormat {.frames = 120}};
		if (!flat) {
			offer.eyes_width  = EYES.width * 2;
			offer.eyes_height = EYES.height;
		}
		return offer;
	}
	bool Begin(Face face = Face::Headset) {
		const bool begun = app.Begin(Hidden(AddressText(host.Door(0)).data(), SECRET_FILE, face), error);
		CHECK(begun);
		return begun;
	}
	void Step() {
		goes_on            = goes_on && app.Step(error);
		const uint64_t now = NowUs();
		host.Pads().Look(now, told);
		const bool is = host.Status().covered;
		coverings += is && !std::exchange(covered, is) ? 1 : 0;
		covered = is;
		const auto wanted = host.NextPicture(now);
		if (sends && wanted.connection != 0 && wanted.eyes != flat) {
			const auto&              made = flat ? m_flat : m_eyes;
			std::vector<uint8_t>     bytes;
			std::vector<PacketPlace> places;
			std::vector<uint16_t>    tables;
			for (const auto& p: made.packets) {
				places.push_back({static_cast<uint32_t>(bytes.size()), static_cast<uint32_t>(p.size())});
				bytes.insert(bytes.end(), p.begin(), p.end());
			}
			for (size_t i = 0; i < made.tables.size() / 2; i++) {
				tables.push_back(TablePlace(made.tables, i));
			}
			auto facts  = made.facts;
			facts.frame = ++m_frame;
			if (!flat) { // as a title does: for the head and the lenses that it was told last
				facts.headset_state = told.state.number;
				facts.head          = told.state.head;
				facts.lenses        = told.state.lenses;
			}
			host.SendPicture(now, wanted, facts, tables, {bytes, places, made.coarse});
		}
		m_sound_at = m_sound_at != 0 ? m_sound_at : now;
		for (static constexpr std::array<uint8_t, 480> PIECE = {}; m_sound_at <= now; m_sound_at += 2500) {
			host.SendSound(PIECE);
		}
		pad = {};
		for (uint8_t i = 0; i < MAX_PADS && pad.plugged == 0; i++) {
			if (host.Pads().Look(now, i, pad)) {
				host.Pads().SetEffects(now, i, effects);
			} else {
				pad = {};
			}
		}
	}
	bool Until(const std::function<bool()>& is_so, uint64_t most_us = 10 * SECOND_US) {
		for (const uint64_t end = NowUs() + most_us; !is_so();) {
			if (NowUs() > end || !goes_on) {
				return false;
			}
			Step();
		}
		return true;
	}
	void For(uint64_t us) {
		Until([] { return false; }, us);
	}
	void Tap(const std::string& input) {
		headset.Set(input, 1);
		For(80000);
		headset.Set(input, 0);
		For(80000);
	}
	// The right hand points at a place of the pages, 0 to 1.
	void PointAt(float x, float y) {
		const auto    layers = headset.Layers();
		const auto    last   = std::find_if(layers.rbegin(), layers.rend(), [](const auto& l) { return !l.around && l.width > 32; }); // (the beam, its dot and the controllers are before it)
		const auto&   page   = last != layers.rend() ? *last : layers.at(0);
		const Vector3 to     = Joined(page.pose, {{0, 0, 0, 1}, {(x - 0.5f) * page.size[0], (0.5f - y) * page.size[1], 0}}).position;
		const Vector3 from   = {0.2f, 1.3f, -0.3f};
		const Vector3 way    = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
		const float   yaw    = std::atan2(-way[0], -way[2]);
		const float   pitch  = std::atan2(way[1], std::hypot(way[0], way[2]));
		headset.Hold(1, Joined(Upright(yaw, from), {{std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)}, {}}));
		For(60000);
	}
	// And presses what does this.
	bool Press(Act act, int which = 0) {
		const auto& pages = app.ThePages();
		const auto  find  = [&] { return std::ranges::find_if(pages.Elements(), [&](const Element& e) { return e.act == act && e.which == which && e.enabled; }); };
		auto        at    = find();
		for (int i = 0; i < 20 && at != pages.Elements().end() && at->scrolls && (pages.Shown(*at).y < pages.View().y || pages.Shown(*at).Bottom() > pages.View().Bottom()); i++) {
			Tap("left/input/dpad_down/click"); // it is farther down the page
			For(200000);
			at = find();
		}
		if (at == pages.Elements().end()) {
			return false;
		}
		const Rect  r    = pages.Shown(*at);
		const auto  size = app.TheHeadset().PagesSize();
		const float x    = (r.x + r.w / 2) * pages.Scale() / static_cast<float>(size.width);
		const float y    = (r.y + r.h / 2) * pages.Scale() / static_cast<float>(size.height);
		PointAt(x, y);
		For(400000); // the pages take no press before it could be seen what it is for
		Tap("right/input/trigger/value");
		return true;
	}
	[[nodiscard]] bool IsSeen() const { return headset.IsRunning() && !headset.Layers().empty(); }
	[[nodiscard]] bool IsAt(Page page) const { return !app.ThePages().Alone() && app.ThePages().Where() == page; }

private:
	MadeUpPicture m_eyes;
	MadeUpPicture m_flat;
	uint32_t      m_frame    = 0;
	uint64_t      m_sound_at = 0;
};

void Save(const Seen& seen, const std::string& file) {
	SDL_Surface* picture = SDL_CreateSurfaceFrom(static_cast<int>(seen.width), static_cast<int>(seen.height), SDL_PIXELFORMAT_ABGR8888, const_cast<uint8_t*>(seen.rgba.data()),
	                                             static_cast<int>(seen.width * 4));
	CHECK(SDL_SavePNG(picture, file.c_str()));
	SDL_DestroySurface(picture);
}

// The pointer goes over a page that stands still, and changes nothing on it: then nothing is drawn. (Without the controllers, for one that moves is drawn anew.)
void PointerMoves(MadeUpCoder& coder, const SessionSecret& secret) {
	SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_HANDS", "off", true);
	{
		Whole w(coder, secret, {.rate = 90});
		if (w.Begin() && w.Until([&] { return w.app.Status().link == LinkStep::Connected && w.app.ThePages().Where() == Page::Library; })) {
			w.For(100000);
			CHECK(w.Press(Act::GoTo, static_cast<int>(Page::Settings)) && w.IsAt(Page::Settings));
			w.PointAt(0.985f, 0.4f); // beside all that is on it
			w.For(500000);
			const auto     from  = w.headset.Layers();
			const uint32_t drawn = w.headset.Drawn();
			CHECK(from.size() == 3 && from[2].width == 32);
			for (const float y: {0.5f, 0.6f, 0.7f}) {
				w.PointAt(0.985f, y);
			}
			const auto to = w.headset.Layers();
			CHECK(to.size() == 3 && from.size() == 3 && to[2].pose.position[1] < from[2].pose.position[1] - 0.1f && w.headset.Drawn() == drawn);
		} else {
			CHECK(false);
		}
	}
	SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_HANDS");
}

void InTheHeadset(MadeUpCoder& coder, const SessionSecret& secret) {
	Whole w(coder, secret, {.rate = 90, .models = MadeUpHeadset::Wish::Models::Moving});
	if (!w.Begin()) {
		return;
	}
	CHECK(w.app.InHeadset() && w.app.Data().State().headset && w.app.Data().State().follows_eyes);
	w.headset.Gaze(Vector3 {0, 0.6f, -0.8f});

	// The pages hang in the room, and the ray works them.
	CHECK(w.Until([&] { return w.app.Status().link == LinkStep::Connected && w.app.ThePages().Where() == Page::Library; }));
	CHECK(w.headset.Layers().size() >= 1 && Near(w.headset.Layers()[0].pose.position, {0, 1.6f, -2.4f}));
	w.PointAt(0.5f, 0.5f);
	const auto hands = [&] { return std::ranges::count_if(w.headset.Layers(), [](const auto& l) { return l.around && l.width <= 640; }); };
	CHECK(w.Until([&] { return hands() == 2; }, 3 * SECOND_US) && w.headset.Layers().size() == 5 && w.headset.Layers()[1].width == 16 && w.headset.Layers()[2].width == 32 && w.headset.ModelsRead() == 2); // the ray, its dot, and both controllers
	CHECK(w.Press(Act::GoTo, static_cast<int>(Page::Settings)) && w.IsAt(Page::Settings));
	{ // With a page, the beam and both controllers before the player nothing is drawn while nothing changes. (In the library a ring turns for as long as the title has sent no picture.)
		w.For(500000);
		const uint32_t drawn = w.headset.Drawn(), shown = w.headset.Pictures();
		w.For(500000);
		CHECK(w.headset.Drawn() == drawn && w.headset.Pictures() > shown + 10 && w.headset.Layers().size() == 5 && hands() == 2);
	}
	CHECK(w.Until([&] { return w.told.state.gaze.has_value(); }, SECOND_US));
	CHECK(w.Press(Act::Change, SETTING_EYES) && !w.app.Data().State().settings.eyes);
	CHECK(w.Until([&] { return w.told.state.number != 0 && !w.told.state.gaze; }, SECOND_US));
	CHECK(w.Press(Act::Change, SETTING_EYES) && w.app.Data().State().settings.eyes);
	w.Tap("left/input/bumper/click"); // as on a pad
	CHECK(w.IsAt(Page::Library));

	// The title comes, for both eyes.
	w.sends = true;
	CHECK(w.Until([&] { return w.app.ThePages().Alone() && w.app.TitleHasPads() && w.headset.Layers().size() == 1 && w.headset.Layers()[0].around; }));
	w.headset.Head(Upright(0.2f, {0.1f, 1.55f, 0}));
	const auto asked = w.headset.ModelCalls();
	w.For(200000);
	CHECK(hands() == 0 && w.headset.ModelCalls() == asked); // The title has its own. (AppWindow says so, and HeadsetScreen is the net: this fails only without both. hand_tests has the screen by itself)
	CHECK(w.told.state.worn && w.told.state.head && Near(Heading(w.told.state.head->orientation), 0.2f) && w.told.state.lenses && w.told.state.gaze && w.told.state.hands[0]);
	const double likeness = Near(w.headset.See(0, 500, 500), [&](float x, float y) { return std::optional(ByThePanel(MadeUpColour(EYES, 30, 0, x, y))); });
	std::printf("the left eye, by way of the host: %.1f dB\n", likeness);
	CHECK(likeness > 34);
	CHECK(w.host.Status().app.head && w.host.Status().app.eyes && w.host.Status().agreed.eyes && w.host.Status().agreed.width == 1024);

	// The headset's own menu, and then nobody wears it: the title hears of both, and its pad stays. For a moment it is not said.
	CHECK(w.Until([&] { return w.pad.plugged != 0; }, SECOND_US) && !w.host.Status().covered);
	w.headset.OwnMenu(true);
	w.For(100000);
	w.headset.OwnMenu(false);
	w.For(500000);
	CHECK(!w.host.Status().covered && w.coverings == 0);
	w.headset.OwnMenu(true);
	CHECK(w.Until([&] { return w.host.Status().covered; }, SECOND_US) && w.told.state.worn && !w.told.state.hands_are && w.pad.plugged != 0);
	w.headset.OwnMenu(false);
	CHECK(w.Until([&] { return !w.host.Status().covered; }, SECOND_US));
	w.headset.TakeOff();
	CHECK(w.Until([&] { return w.host.Status().covered && !w.told.state.worn; }, 3 * SECOND_US));
	w.headset.PutOn();
	CHECK(w.Until([&] { return !w.host.Status().covered && w.told.state.worn && w.app.TitleHasPads(); }, 3 * SECOND_US) && w.coverings == 2); // (the controllers are the title's a moment later, by HANDS_US)

	// Its controllers are a pad.
	CHECK(w.Until([&] { return w.pad.plugged != 0; }, SECOND_US) && w.pad.about.profile.data() == std::string("/interaction_profiles/valve/frame_controller_valve"));
	w.Tap("right/input/a/click");
	CHECK(w.pad.state.presses[static_cast<size_t>(PadButton::South)] == 1);
	w.headset.Set("left/input/trigger/value", 1);
	w.headset.Set("right/input/squeeze/value", 1);
	CHECK(w.Until([&] { return w.pad.state.triggers[0] == 32767 && w.pad.state.grips[1] == 32767; }, SECOND_US));
	w.headset.Set("left/input/trigger/value", 0);
	w.headset.Set("right/input/squeeze/value", 0);
	const auto has = [](uint32_t bits, PadButton b) { return (bits >> static_cast<uint32_t>(b) & 1u) != 0; };
	CHECK(has(w.pad.about.hand_buttons[0], PadButton::Back) && has(w.pad.about.hand_buttons[1], PadButton::West) && (w.pad.about.hand_feels[1] & PART_MENU) != 0);
	CHECK(w.pad.about.hand_grips[0] == GripKind::TwoStages && w.told.state.aims[0] && w.told.state.aims[1]);
	w.headset.Set("left/input/thumbstick/touch", 1);
	w.headset.Set("right/input/squeeze/click", 1);
	CHECK(w.Until([&] { return w.pad.state.felt[0] == PART_STICK && w.pad.state.second_stages[1] == 32767; }, SECOND_US) && w.pad.state.held == 0 && w.pad.state.felt[1] == 0);
	w.headset.Set("right/input/squeeze/click", 0);
	w.headset.TakeShakes();
	w.effects.haptics[0] = {1, 60};
	w.Step();
	w.effects = {}; // over before the next picture
	std::vector<MadeUpHeadset::Shake> shakes;
	w.Until([&] { // (a processor in place of a graphics card needs longer than the motor)
		const auto more = w.headset.TakeShakes();
		shakes.insert(shakes.end(), more.begin(), more.end());
		return !shakes.empty() && shakes.back().strength == 0;
	}, 5 * SECOND_US);
	CHECK(!shakes.empty() && shakes[0].hand == 0 && Near(shakes[0].strength, 0.8f) && shakes.back().strength == 0);

	// The emulator's menu before it, then the app's own panel by the chord.
	const MadeUpMenu menu;
	CHECK(w.Until([&] { return w.host.SetOverlay(menu.Whole(true)) != OverlayTaken::Later; }, SECOND_US));
	CHECK(w.Until([&] { return w.headset.Layers().size() == 2; }, 2 * SECOND_US) && Near(w.headset.Layers()[1].size[0], 1.92f));
	CHECK(w.Until([&] { return w.host.SetOverlay({}) != OverlayTaken::Later; }, SECOND_US));
	CHECK(w.Until([&] { return w.headset.Layers().size() == 1; }, 2 * SECOND_US));
	w.headset.Set("left/input/bumper/click", 1);
	w.headset.Set("right/input/bumper/click", 1);
	w.For(80000);
	w.headset.Set("left/input/view/click", 1);
	CHECK(w.Until([&] { return w.IsAt(Page::Panel); }, SECOND_US) && !w.app.TitleHasPads());
	CHECK(w.Until([&] { return w.pad.state.felt[0] == 0; }, SECOND_US)); // the finger is on the stick all the time
	for (const char* input: {"left/input/bumper/click", "right/input/bumper/click", "left/input/view/click"}) {
		w.headset.Set(input, 0);
	}
	w.For(200000);
	CHECK(w.headset.Layers().size() >= 2 && w.headset.Layers()[0].around && Near(w.headset.Layers()[1].size[0], 1.92f) && hands() == 2);
	CHECK(w.pad.state.presses[static_cast<size_t>(PadButton::Back)] == 0);
	w.headset.TakeShakes();
	w.effects.low_motor = 65535; // the title goes on behind it, and nothing of it is felt
	w.For(200000);
	CHECK(w.headset.TakeShakes().empty());
	w.effects = {};
	w.For(400000);
	w.Tap("right/input/b/click");
	CHECK(w.app.ThePages().Alone() && hands() == 0);
	CHECK(w.Until([&] { return w.pad.state.felt[0] == PART_STICK; }, SECOND_US));

	// It is taken off and put on, and the player looks straight ahead anew.
	const uint32_t recentred = w.told.recentred;
	w.headset.TakeOff();
	CHECK(w.Until([&] { return !w.told.state.worn; }, 3 * SECOND_US) && !w.app.TitleHasPads() && w.pad.plugged != 0);
	w.headset.PutOn();
	CHECK(w.Until([&] { return w.told.state.worn && w.app.TitleHasPads(); }, 3 * SECOND_US));
	w.For(2 * SECOND_US);
	w.headset.Recentre();
	CHECK(w.Until([&] { return w.told.recentred == recentred + 1 && w.told.state.head && Near(Heading(w.told.state.head->orientation), 0); }, 2 * SECOND_US));
	// And in the title.
	w.headset.Head(Upright(0.6f, {0.3f, 1.5f, 0.2f}));
	CHECK(w.Until([&] { return w.told.state.head && !Near(Heading(w.told.state.head->orientation), 0); }, 2 * SECOND_US) && w.told.recentred == recentred + 1);
	CHECK(w.host.Pads().Recentre());
	CHECK(w.Until([&] { return w.told.recentred == recentred + 2 && w.told.state.head && Near(Heading(w.told.state.head->orientation), 0); }, 2 * SECOND_US));
	w.For(300000);
	CHECK(w.told.recentred == recentred + 2);

	// The title leaves VR: its picture hangs in the room, no larger than it is of use there.
	w.flat = true;
	w.host.Offer(w.Gives());
	CHECK(w.Until([&] { return w.headset.Layers().size() == 1 && !w.headset.Layers()[0].around && w.headset.Layers()[0].width == 1280; }));

	// It ends.
	w.host.SendAway({.reason = CloseReason::TitleEnded});
	CHECK(w.Until([&] { return w.app.ThePages().Asked() == Question::Problem && !w.app.ThePages().Alone(); }, 3 * SECOND_US));
	w.For(100000);
	CHECK(!w.headset.Layers().empty() && w.app.TheScreen().Figures().refused == 0 && w.app.Sound().pieces > 100);
	w.headset.Quit();
	CHECK(!w.Until([] { return false; }, SECOND_US) && !w.goes_on && !w.error.Any());
}

// The whole app with controllers that have neither stick nor letters: into a page and out of it, and into the title.
void Wands(MadeUpCoder& coder, const SessionSecret& secret) {
	const std::string kind = "/interaction_profiles/htc/vive_controller";
	Whole             w(coder, secret, {.rate = 90, .controllers = kind});
	if (!w.Begin()) {
		return;
	}
	const auto press = [&](const std::string& hand, float x, float y) { // of the trackpad
		w.headset.Finger(hand == "left" ? 0 : 1, x, y);
		w.headset.Set(hand + "/input/trackpad/touch", 1);
		w.Tap(hand + "/input/trackpad/click");
		w.headset.Set(hand + "/input/trackpad/touch", 0);
		w.headset.Finger(hand == "left" ? 0 : 1, 0, 0);
	};
	CHECK(w.Until([&] { return w.app.Status().link == LinkStep::Connected && w.app.ThePages().Where() == Page::Library; }));
	w.PointAt(0.5f, 0.5f);
	CHECK(w.Press(Act::GoTo, static_cast<int>(Page::Settings)) && w.IsAt(Page::Settings));
	press("right", 0, 0.8f);
	CHECK(w.IsAt(Page::Library));
	w.sends = true;
	CHECK(w.Until([&] { return w.app.ThePages().Alone() && w.app.TitleHasPads() && w.pad.plugged != 0; }));
	CHECK(w.pad.about.profile.data() == kind && w.pad.about.hand_grips[0] == GripKind::Click && w.pad.about.hand_feels[0] == PART_TRACKPAD);
	const auto presses = [&](PadButton b) { return w.pad.state.presses[static_cast<size_t>(b)]; };
	press("right", 0, -0.8f);
	press("left", 0, 0.8f);
	press("left", 0.1f, 0);
	w.Tap("left/input/squeeze/click");
	CHECK(presses(PadButton::South) == 1 && presses(PadButton::North) == 1 && presses(PadButton::LeftStick) == 1 && presses(PadButton::LeftShoulder) == 1);
	w.headset.Finger(0, 0, 0.5f);
	w.headset.Set("left/input/trackpad/touch", 1);
	CHECK(w.Until([&] { return w.pad.state.sticks[1] == -32767; }, SECOND_US));
}

// A window that goes into the headset for a title that is for one, and comes back each time: at the title's end, by the player's wish, and because the headset is gone. The host is the same all the
// time, and nobody is there to tell of its titles.
void ForATitle(MadeUpCoder& coder, const SessionSecret& secret) {
	Whole w(coder, secret, {.rate = 90});
	w.flat  = true;
	w.sends = true;
	w.host.Offer(w.Gives());
	if (!w.Begin(Face::Automatic)) {
		return;
	}
	auto&             data      = w.app.Data();
	const std::string system    = data.State().systems.at(0).id;
	const auto        in_window = [&] { return !w.app.InHeadset() && w.app.ThePages().Alone() && w.app.TitleHasPads(); };
	const auto        in_there  = [&] { return w.app.InHeadset() && w.app.TitleHasPads() && w.headset.Layers().size() == 1 && w.headset.Layers()[0].around && w.told.state.worn; };
	const auto        library   = [&] { return !w.app.InHeadset() && !w.headset.IsRunning() && !w.app.ThePages().Alone() && !w.app.Data().State().headset; };
	const auto        becomes   = [&](bool flat) {
		w.flat = flat;
		w.host.Offer(w.Gives());
	};
	const auto draws = [&] { // the window's screen does (a page that stands still is drawn twice a second, and looked at more often)
		const uint64_t frames = w.app.TheScreen().Figures().frames;
		int            rounds = 0;
		return w.Until([&] { return ++rounds > 10 && w.app.TheScreen().Figures().frames > frames + 1; }, 2 * SECOND_US);
	};
	// A flat one stays in the window, and nobody asks the headset for anything.
	CHECK(w.Until(in_window) && w.headset.Sessions() == 0 && !w.host.Status().app.head && w.app.Data().State().headset == false);
	uint32_t sessions = 0;
	for (int round = 0; round < 3; round++) {
		becomes(false);
		CHECK(w.Until(in_there) && w.headset.Sessions() == ++sessions && data.State().follows_eyes);
		CHECK(w.host.Status().app.head && w.host.Status().app.eyes && w.host.Status().app.eyes_width == 3072 && w.host.Status().agreed.eyes);
		CHECK(w.Until([&] { return w.pad.plugged != 0; }, SECOND_US) && w.pad.about.profile.data() == std::string("/interaction_profiles/valve/frame_controller_valve"));
		const uint32_t connection = w.app.Status().connection;
		const uint64_t pictures   = w.app.TheScreen().Figures().pictures;
		CHECK(w.Until([&] { return w.app.TheScreen().Figures().pictures > pictures + 3; }, 5 * SECOND_US)); // (a processor in place of a graphics card)
		// Flat for a while: it stays in there.
		becomes(true);
		CHECK(w.Until([&] { return w.headset.Layers().size() == 1 && !w.headset.Layers()[0].around; }) && w.app.InHeadset());
		becomes(false);
		CHECK(w.Until(in_there));
		// To the library and back: the same connection, and the sound goes on.
		data.ShowPages();
		CHECK(w.Until(library, 2 * SECOND_US) && draws() && w.IsAt(Page::Library));
		CHECK(w.Until([&] { return !w.told.state.worn && w.pad.plugged == 0; }, SECOND_US) && w.app.Status().connection == connection);
		const auto sound = w.app.Sound();
		w.For(300000);
		CHECK(w.app.Sound().pieces > sound.pieces + 50);
		w.sends = false; // the title stands still: its last picture is what is seen
		w.For(100000);
		data.Continue();
		CHECK(w.Until(in_there) && w.app.Status().connection == connection && w.headset.Sessions() == ++sessions);
		w.sends = true;
		// The title ends.
		w.host.SendAway({.reason = CloseReason::TitleEnded});
		CHECK(w.Until(library, 3 * SECOND_US) && draws() && w.app.ThePages().Asked() == Question::Problem && data.State().problem == Problem::Ended);
		becomes(true);
		data.DismissProblem();
		data.Connect(system);
		CHECK(w.Until(in_window) && !w.host.Status().app.head && !w.app.Status().agreed.eyes);
	}

	// It is lost in the middle: the library, and the title goes on behind it. There is no other one, so the window shows it then.
	becomes(false);
	CHECK(w.Until(in_there));
	const uint32_t connection = w.app.Status().connection;
	sessions                  = w.headset.Sessions();
	w.headset.Plug(false);
	w.headset.Lose();
	CHECK(w.Until(library, 2 * SECOND_US) && draws() && w.IsAt(Page::Library) && data.State().problem == Problem::None);
	w.For(500000);
	CHECK(w.app.Status().connection == connection && w.app.Status().link == LinkStep::Connected && !w.app.InHeadset() && w.headset.Sessions() == sessions);
	data.Continue();
	CHECK(w.Until([&] { return in_window() && w.app.Status().connection == connection + 1; }) && !w.host.Status().app.head && w.host.Status().agreed.eyes);
	const uint64_t pictures = w.app.TheScreen().Figures().pictures;
	CHECK(w.Until([&] { return w.app.TheScreen().Figures().pictures > pictures + 3; }, 2 * SECOND_US)); // the left eye
	// It is there again.
	w.headset.Plug(true);
	w.For(300000);
	CHECK(in_window());
	data.ShowPages();
	w.For(100000);
	data.Continue();
	CHECK(w.Until(in_there) && w.host.Status().app.head);
	// The player ends the app from within the headset: that ends its part in there.
	w.headset.Quit();
	CHECK(w.Until(library, 2 * SECOND_US) && draws() && w.goes_on && w.IsAt(Page::Library));
	// The graphics card is lost in there.
	data.Continue();
	CHECK(w.Until(in_there));
	w.app.TheScreen().PretendLost();
	CHECK(w.Until(library, 2 * SECOND_US) && draws() && w.goes_on);
	data.Continue();
	CHECK(w.Until(in_there));
	w.app.End();
	CHECK(!w.headset.IsRunning() && !w.error.Any());

	// Nobody has one, and one that does not work: the window shows it.
	for (const MadeUpHeadset::Wish& wish: {MadeUpHeadset::Wish {.runtime = false}, MadeUpHeadset::Wish {.plugged = false}, MadeUpHeadset::Wish {.format = VK_FORMAT_R5G6B5_UNORM_PACK16}}) {
		Whole n(coder, secret, wish);
		n.sends = true;
		CHECK(n.Begin(Face::Automatic) && n.Until([&] { return n.app.ThePages().Alone() && n.app.TitleHasPads() && n.app.TheScreen().Figures().pictures > 3; }) && !n.app.InHeadset());
		CHECK(!n.host.Status().app.head && n.app.Status().connection == 1);
	}
	Whole n(coder, secret); // the window alone
	n.sends = true;
	CHECK(n.Begin(Face::Window) && n.Until([&] { return n.app.TitleHasPads() && n.app.TheScreen().Figures().pictures > 3; }) && !n.app.InHeadset() && n.headset.Sessions() == 0);
}

std::string Read(const std::filesystem::path& file) {
	std::ifstream in(file, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), {}};
}

// SteamVR's menu is open when the title comes: it is asked to close it, once. What the player opens then stays.
void SteamVrsMenu(MadeUpCoder& coder, const SessionSecret& secret) {
	constexpr uint64_t STAYS = MenuInTheWay::STAYS_US;
	MenuInTheWay       menu;
	CHECK(!menu.Close(true, false, SECOND_US) && !menu.Close(true, false, 3 * SECOND_US)); // nobody has come in
	menu.Entered(SECOND_US);
	CHECK(!menu.Close(true, false, SECOND_US) && !menu.Close(true, false, SECOND_US + STAYS - 1) && menu.Close(true, false, SECOND_US + STAYS) && !menu.Close(true, false, 3 * SECOND_US));
	menu.Entered(SECOND_US);
	CHECK(!menu.Close(true, false, SECOND_US) && !menu.Close(true, true, SECOND_US + 1000) && !menu.Close(true, false, 2 * SECOND_US) && !menu.Close(true, false, 3 * SECOND_US)); // it closed by itself
	menu.Entered(SECOND_US);
	CHECK(!menu.Close(false, false, 2 * SECOND_US) && !menu.Close(true, false, 3 * SECOND_US) && menu.Close(true, false, 3 * SECOND_US + STAYS)); // since it is worn
	menu.Entered(SECOND_US);
	CHECK(!menu.Close(true, false, SECOND_US + MenuInTheWay::LOOKS_US) && !menu.Close(true, false, SECOND_US + 2 * MenuInTheWay::LOOKS_US));
	menu.Entered(SECOND_US);
	menu.Left();
	CHECK(!menu.Close(true, false, SECOND_US) && !menu.Close(true, false, 3 * SECOND_US));
#if defined(__linux__)
	const auto folder = std::filesystem::absolute(OwnName("headset-tests-steamvr"));
	std::filesystem::remove_all(folder);
	const auto write = [](const std::filesystem::path& to, const std::string& text) { std::ofstream(to, std::ios::binary) << text; };
	std::filesystem::create_directories(folder);
	write(folder / "paths", R"({"runtime": ["/not/there", ")" + folder.string() + R"("], "version": 1})");
	CHECK(SteamVrFolder(folder / "paths") == folder);
	for (const char* const wrong: {R"({"runtime": ["here"]})", R"({"runtime": []})", R"({"runtime": "/"})", "{}", "no"}) {
		write(folder / "paths", wrong);
		CHECK(SteamVrFolder(folder / "paths").empty());
	}
	CHECK(SteamVrFolder(folder / "none").empty());
	SteamVrTool tool;
	CHECK(!tool.Find(folder) && !tool.Ask("--hidedashboard") && tool.News().empty());
	for (const char* const system: {"linux64", "linuxarm64"}) {
		const auto place = folder / "bin" / system;
		std::filesystem::create_directories(place);
		write(place / "vrcmd", "#!/bin/sh\necho \"$*$SteamAppId\" >> '" + (folder / "asked").string() + "'\n");
		std::filesystem::permissions(place / "vrcmd", std::filesystem::perms::owner_all);
	}
	{
		Whole w(coder, secret, {.menu_open = true, .rate = 90});
		w.sends = true;
		Options options = Hidden(AddressText(w.host.Door(0)).data(), SECRET_FILE, Face::Automatic);
		options.steamvr = folder;
		CHECK(w.app.Begin(options, w.error));
		const auto in_there = [&] { return w.app.InHeadset() && w.app.TitleHasPads() && w.told.state.worn; };
		CHECK(w.Until([&] { return Read(folder / "asked") == "--hidedashboard\n"; }, 20 * SECOND_US));
		w.headset.OwnMenu(false);
		CHECK(w.Until(in_there));
		w.headset.OwnMenu(true); // the player's
		w.For(2 * SECOND_US);
		CHECK(Read(folder / "asked") == "--hidedashboard\n");
		w.headset.OwnMenu(false);
		w.app.Data().ShowPages();
		CHECK(w.Until([&] { return !w.app.InHeadset(); }, 2 * SECOND_US));
		w.app.Data().Continue(); // the next time it is in the way again
		CHECK(w.Until([&] { return Read(folder / "asked") == "--hidedashboard\n--hidedashboard\n"; }, 20 * SECOND_US));
	}
	// Options held on the pages of the flat window: SteamVR is asked to recentre, once, and by a program that does not take itself for this app.
	std::filesystem::remove(folder / "asked");
	{
		Whole   w(coder, secret);
		Options options = Hidden(AddressText(w.host.Door(0)).data(), SECRET_FILE, Face::Window);
		options.steamvr = folder;
		SDL_setenv_unsafe("SteamAppId", "1", 1);
		CHECK(w.app.Begin(options, w.error) && w.Until([&] { return !w.app.TitleHasPads() && w.IsAt(Page::Library); }));
		SDL_Event e      = {};
		e.type           = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
		e.gbutton.which  = 77;
		e.gbutton.button = SDL_GAMEPAD_BUTTON_START;
		e.gbutton.down   = true;
		SDL_PushEvent(&e);
		w.For(SECOND_US / 2);
		CHECK(!std::filesystem::exists(folder / "asked"));
		CHECK(w.Until([&] { return Read(folder / "asked") == "--recenter\n"; }, 10 * SECOND_US));
		w.For(2 * SECOND_US);
		CHECK(Read(folder / "asked") == "--recenter\n");
		SDL_unsetenv_unsafe("SteamAppId");
	}
	std::filesystem::remove_all(folder);
#endif
}

// The headset is taken off in the middle of a title, and the player sits down at the window. Escape or a click there brings the app back, but nothing else does, and not while somebody wears the headset.
// Put on again, it goes on in there as long as the title plays.
void AtTheWindow(MadeUpCoder& coder, const SessionSecret& secret, const MadeUpHeadset::Wish& wish) {
	Whole w(coder, secret, wish);
	w.sends = true;
	if (!w.Begin(Face::Automatic)) {
		return;
	}
	auto&             data      = w.app.Data();
	const std::string system    = data.State().systems.at(0).id;
	const auto        in_there  = [&] { return w.app.InHeadset() && w.app.TitleHasPads() && w.headset.Layers().size() == 1 && w.headset.Layers()[0].around && w.told.state.worn; };
	const auto        at_window = [&] { return !w.app.InHeadset() && w.IsAt(Page::Library) && !data.State().headset && !w.told.state.worn && !w.app.TitleHasPads(); };
	const auto        press     = [](bool escape) {
		SDL_Event e = {};
		e.type      = escape ? SDL_EVENT_KEY_DOWN : SDL_EVENT_MOUSE_BUTTON_DOWN;
		if (escape) {
			e.key.scancode = SDL_SCANCODE_ESCAPE;
			e.key.key      = SDLK_ESCAPE;
			e.key.down     = true;
		} else {
			e.button.button = SDL_BUTTON_LEFT;
			e.button.down   = true;
			e.button.clicks = 1;
		}
		SDL_PushEvent(&e);
		e.type = escape ? SDL_EVENT_KEY_UP : SDL_EVENT_MOUSE_BUTTON_UP;
		escape ? void(e.key.down = false) : void(e.button.down = false);
		SDL_PushEvent(&e);
	};
	const auto lies = [&] { // it was taken off, and that alone changes nothing
		w.headset.TakeOff();
		return w.Until([&] { return !w.told.state.worn; }, 3 * SECOND_US) && (w.For(1500000), w.app.InHeadset());
	};
	const auto draws = [&] { // the window's screen does, and is not held up by the headset (a page that stands still is drawn twice a second, and looked at more often)
		const uint64_t frames = w.app.TheScreen().Figures().frames;
		int            rounds = 0;
		return w.Until([&] { return ++rounds > 10 && w.app.TheScreen().Figures().frames > frames + 1; }, 2 * SECOND_US);
	};
	CHECK(w.Until(in_there));
	const uint32_t connection = w.app.Status().connection;
	for (const bool escape: {true, false}) {
		press(escape); // it is worn: Escape is the panel's key in there, and a click is the title's
		w.For(300000);
		CHECK(w.app.InHeadset() && w.told.state.worn && (escape ? w.IsAt(Page::Panel) : w.app.ThePages().Alone()));
		data.Continue();
		CHECK(w.Until(in_there, 2 * SECOND_US));
		CHECK(lies());
		press(escape);
		CHECK(w.Until(at_window, 3 * SECOND_US) && draws() && w.host.Status().covered); // the title goes on, and nobody sees it
		const uint32_t sessions = w.headset.Sessions();
		w.For(SECOND_US);
		CHECK(at_window() && w.headset.Sessions() == sessions && w.app.Status().connection == connection);
		w.headset.PutOn();
		CHECK(w.Until([&] { return in_there() && !w.host.Status().covered; }) && w.app.Status().connection == connection);
	}
	// By hand from the window: that goes in too, and it waits there to be put on.
	CHECK(lies());
	press(true);
	CHECK(w.Until(at_window, 3 * SECOND_US));
	data.Continue();
	CHECK(w.Until([&] { return w.app.InHeadset(); }));
	w.headset.PutOn();
	CHECK(w.Until(in_there));
	// The player leaves the app from the headset's own menu: the title goes on, and hears that nobody plays until it is shown again.
	w.headset.OwnMenu(true);
	CHECK(w.Until([&] { return w.host.Status().covered; }, SECOND_US));
	w.headset.Quit();
	CHECK(w.Until([&] { return !w.app.InHeadset(); }, 3 * SECOND_US));
	w.For(300000);
	CHECK(w.goes_on && w.host.Status().covered && w.app.Status().connection == connection);
	w.headset.OwnMenu(false);
	data.Continue();
	CHECK(w.Until([&] { return in_there() && !w.host.Status().covered; }));
	// The title ends while the player is at the window: nobody waits for the headset any more.
	CHECK(lies());
	press(true);
	CHECK(w.Until(at_window, 3 * SECOND_US));
	w.host.SendAway({.reason = CloseReason::TitleEnded});
	CHECK(w.Until([&] { return data.State().problem == Problem::Ended; }, 3 * SECOND_US));
	w.For(300000);
	w.headset.PutOn();
	w.For(500000);
	CHECK(!w.app.InHeadset() && !w.headset.IsRunning());
	data.DismissProblem();
	data.Connect(system);
	CHECK(w.Until(in_there));
	// Its software ends meanwhile.
	CHECK(lies());
	press(false);
	CHECK(w.Until(at_window, 3 * SECOND_US));
	w.headset.Lose();
	w.For(500000);
	w.headset.PutOn();
	w.For(300000);
	CHECK(w.goes_on && !w.app.InHeadset() && w.IsAt(Page::Library) && w.app.Status().link == LinkStep::Connected);
	data.Continue();
	CHECK(w.Until(in_there));
	// And the app ends while it waits.
	CHECK(lies());
	press(true);
	CHECK(w.Until(at_window, 3 * SECOND_US));
	w.app.End();
	CHECK(!w.headset.IsRunning() && !w.error.Any());
}

// The same at any time.
void ComingAndGoing(MadeUpCoder& coder, const SessionSecret& secret, uint64_t seconds) {
	Whole            w(coder, secret);
	std::minstd_rand random(static_cast<uint32_t>(seconds));
	w.sends = true;
	if (!w.Begin(Face::Automatic)) {
		return;
	}
	auto&             data   = w.app.Data();
	const std::string system = data.State().systems.at(0).id;
	const auto        again  = [&] {
		if (w.app.Status().link == LinkStep::None) {
			data.DismissProblem();
			data.Connect(system);
		}
	};
	uint32_t entered = 0;
	bool     was     = false;
	for (const uint64_t end = NowUs() + seconds * SECOND_US; NowUs() < end && w.goes_on;) {
		w.For(random() % 6 * 20000);
		entered += w.app.InHeadset() && !was ? 1 : 0;
		was = w.app.InHeadset();
		switch (random() % 12) {
			case 0:
				w.flat = random() % 2 == 0;
				w.host.Offer(w.Gives());
				break;
			case 1: data.ShowPages(); break;
			case 2:
			case 3:
			case 4: data.Continue(); break;
			case 5: w.headset.Plug(random() % 4 != 0); break;
			case 6: random() % 3 == 0 ? w.headset.Lose() : void(); break;
			case 7: random() % 3 == 0 && w.headset.IsRunning() ? w.headset.Quit() : void(); break;
			case 8: random() % 3 == 0 ? w.host.SendAway({.reason = CloseReason::TitleEnded}) : void(); break;
			case 9: data.OpenPanel(); break;
			default: again(); break;
		}
	}
	CHECK(w.goes_on && !w.error.Any());
	w.headset.Plug(true);
	w.flat = false;
	w.host.Offer(w.Gives());
	data.ShowPages();
	w.For(200000);
	again();
	w.Until([&] { return w.app.Status().link == LinkStep::Connected; });
	data.Continue();
	CHECK(w.Until([&] { return w.app.InHeadset() && w.app.TitleHasPads() && w.headset.Layers().size() == 1 && w.headset.Layers()[0].around && w.host.Status().app.head; }));
	std::printf("%llu s of coming and going: %u times into the headset, %u sessions\n", static_cast<unsigned long long>(seconds), entered, w.headset.Sessions());
}

// All of it at any time. In the end everything is well again.
void Storm(MadeUpCoder& coder, const SessionSecret& secret, uint64_t seconds, bool stops) {
	Whole            w(coder, secret, {.stops = stops});
	std::minstd_rand random(static_cast<uint32_t>(seconds) + (stops ? 7 : 1));
	const MadeUpMenu menu;
	bool             on   = true;
	bool             own  = false;
	const auto       wear = [&](bool is) {
		if (own) { // (its own menu does not stay open when it is taken off)
			w.headset.OwnMenu(false);
			own = false;
		}
		if (is != on) {
			is ? w.headset.PutOn() : w.headset.TakeOff();
			on = is;
		}
	};
	if (!w.Begin()) {
		return;
	}
	w.sends = true;
	uint32_t losses   = 0;
	uint64_t pictures = 0;
	uint64_t new_at   = NowUs(); // whenever the title has to be seen, its pictures have to come
	for (const uint64_t end = NowUs() + seconds * SECOND_US; NowUs() < end && w.goes_on;) {
		const uint64_t now  = w.app.TheScreen().Figures().pictures;
		const bool     must = w.app.Data().ShowsTitle() && w.app.Status().link == LinkStep::Connected && w.told.state.worn;
		CHECK(NowUs() - new_at < 2 * SECOND_US);
		new_at   = !must || now != pictures || NowUs() - new_at > 2 * SECOND_US ? NowUs() : new_at;
		pictures = now;
		static constexpr std::array<const char*, 8> INPUTS = {"right/input/a/click", "right/input/b/click", "right/input/trigger/value", "right/input/menu/click",
		                                                      "left/input/view/click", "left/input/bumper/click", "right/input/bumper/click", "left/input/dpad_down/click"};
		w.For(random() % 4 * 10000);
		w.headset.Set(INPUTS[random() % INPUTS.size()], random() % 2 == 0 ? 0.0f : 1.0f);
		w.headset.Head(Upright(static_cast<float>(random() % 100) / 50 - 1, {0, 1.6f, 0}));
		switch (random() % 24) {
			case 0: wear(random() % 2 == 0); break;
			case 1:
				if (on && w.headset.IsRunning()) {
					own = !own;
					w.headset.OwnMenu(own);
				}
				break;
			case 2: w.headset.RefusePictures(random() % 30); break;
			case 3: w.headset.HoldBackImages(random() % 5); break;
			case 4: w.host.SetOverlay(random() % 2 == 0 ? menu.Whole(random() % 2 == 0) : OverlayPicture {}); break;
			case 5:
				w.flat = random() % 2 == 0;
				w.host.Offer(w.Gives());
				break;
			case 6: w.headset.Recentre(); break;
			case 7: w.headset.Hold(random() % 2, random() % 3 == 0 ? std::nullopt : std::optional(Pose {{0, 0, 0, 1}, {0.1f, 1.3f, -0.3f}})); break;
			case 8:
				if (random() % 4 == 0) {
					w.host.SendAway({.reason = CloseReason::Broken});
				}
				break;
			case 9:
				if (random() % 4 == 0) {
					wear(true); // (when it is lost, what it was is forgotten)
					random() % 2 == 0 ? w.headset.Lose() : w.app.TheScreen().PretendLost();
					losses++;
				}
				break;
			case 10: w.app.Data().OpenPanel(); break;
			case 11:
			case 12:
			case 13:
			case 14:
			case 15: w.app.Data().Continue(); break; // to the title, or there would mostly be pages
			default: break;
		}
	}
	wear(true);
	w.headset.RefusePictures(0);
	for (const char* input: {"right/input/a/click", "right/input/b/click", "right/input/trigger/value", "right/input/menu/click", "left/input/view/click", "left/input/bumper/click",
	                         "right/input/bumper/click", "left/input/dpad_down/click"}) {
		w.headset.Set(input, 0);
	}
	CHECK(w.goes_on && !w.error.Any());
	const auto connected = [&] { return w.app.Status().link == LinkStep::Connected; };
	if (!w.Until(connected, 3 * SECOND_US)) {
		w.app.Data().DismissProblem();
		w.app.Data().Connect(w.app.Data().State().systems.at(0).id);
	}
	CHECK(w.Until(connected));
	w.app.Data().Continue();
	const uint64_t before = w.app.TheScreen().Figures().pictures;
	CHECK(w.Until([&] { return w.app.TheScreen().Figures().pictures > before + 5 && w.headset.Layers().size() >= 1 && w.told.state.worn; }));
	std::printf("%llu s of all kinds of trouble, lost %u times: %llu pictures of the title, %u of the headset\n", static_cast<unsigned long long>(seconds), losses,
	            static_cast<unsigned long long>(w.app.TheScreen().Figures().pictures), w.headset.Pictures());
}

// Which face is taken.
void Faces(const SessionSecret& secret) {
	(void)secret;
	Error error;
	{
		MadeUpHeadset headset({});
		AppWindow     app(MadeUpHeadset::Way());
		CHECK(app.Begin(Hidden("", SECRET_FILE, Face::Window), error) && !app.InHeadset());
		app.End();
		CHECK(app.Begin(Hidden("", SECRET_FILE, Face::Automatic), error) && !app.InHeadset() && app.Step(error) && headset.Sessions() == 0); // until there is a title for it
		app.End();
		CHECK(app.Begin(Hidden("", SECRET_FILE, Face::Headset), error) && app.InHeadset() && app.Step(error));
		app.End();
		CHECK(headset.Broken().empty());
	}
	{ // One that does not work: the window, unless it was asked for.
		MadeUpHeadset headset({.format = VK_FORMAT_R5G6B5_UNORM_PACK16});
		AppWindow     app(MadeUpHeadset::Way());
		CHECK(app.Begin(Hidden("", SECRET_FILE, Face::Automatic), error) && !app.InHeadset() && !error.Any() && app.Step(error));
		CHECK(!app.Begin(Hidden("", SECRET_FILE, Face::Headset), error) && error.Any());
		app.End();
		error.Clear();
	}
	{ // None is there: the window, or it is waited for.
		MadeUpHeadset headset({.plugged = false});
		AppWindow     app(MadeUpHeadset::Way());
		CHECK(app.Begin(Hidden("", SECRET_FILE, Face::Automatic), error) && !app.InHeadset());
		CHECK(app.Begin(Hidden("", SECRET_FILE, Face::Headset), error) && app.InHeadset() && app.Step(error) && headset.Sessions() == 0);
		headset.Plug(true);
		for (const uint64_t end = NowUs() + 5 * SECOND_US; NowUs() < end && headset.Layers().empty();) {
			CHECK(app.Step(error));
		}
		CHECK(headset.Layers().size() == 1);
		app.End();
	}
	AppWindow nobody; // a hidden one never asks for a real headset
	CHECK(nobody.Begin(Hidden("", SECRET_FILE, Face::Automatic), error) && !nobody.InHeadset());
	CHECK(!nobody.Begin(Hidden("", SECRET_FILE, Face::Headset), error) && error.Any());
	nobody.End();
}


// The system puts the app away or brings it back, as Android says it.
void SystemSays(Uint32 what) {
	SDL_Event event {};
	event.type = what;
	SDL_PushEvent(&event);
}

// --picture-test, from the command line on: in a headset that is there from the start, and in a window, which only says where it would be.
void PictureTestByOption(MadeUpCoder& coder, const SessionSecret& secret) {
	const auto folder = std::filesystem::absolute(OwnName("headset-tests-option"));
	const auto says   = [&](const char* what) { return Read(folder / "report.txt").find(what) != std::string::npos; };
	for (const char* const face: {"--headset", "--window"}) {
		std::filesystem::remove_all(folder);
		std::filesystem::create_directory(folder);
		const bool        there = std::strcmp(face, "--headset") == 0;
		const std::string to    = folder.string();
		Options           options;
		CHECK(ReadOptions(std::to_array({face, "--hidden", "--picture-test", "--secret", SECRET_FILE.c_str(), "--report", to.c_str()}), options) && options.picture_test);
		{
			Whole w(coder, secret, {.rate = 90, .takes_half = true});
			CHECK(w.app.Begin(options, w.error) && w.app.InHeadset() == there);
			CHECK(w.Until([&] { return says(there ? "the picture test is seen" : "the picture test is seen in a headset only"); }) && says("in images of kind 97") == there);
		}
		std::filesystem::remove_all(folder);
	}
}

// A headset that is alone, without a PC: it is put away and comes back, has rates to choose from, and its battery is to last. And the report of all that.
void Standalone(MadeUpCoder& coder, const SessionSecret& secret) {
	constexpr uint64_t HANG_US = 900 * SECOND_US; // the results are waited for: how long a processor needs in place of a graphics card depends on what else it does
	const auto folder = std::filesystem::absolute(OwnName("headset-tests-report"));
	const auto file   = folder / "report.txt";
	std::filesystem::remove_all(folder);
	std::filesystem::create_directory(folder);
	std::ofstream(file, std::ios::binary) << "    0.000  step: the graphics card\ncrashed: signal 11\n"; // the last start
	Whole w(coder, secret, {.stops = true, .follows_eyes = false, .rate = 72, .controllers = "/interaction_profiles/meta/touch_controller_plus", .rates = {72, 80, 90, 120, 144, 60}, .has_levels = true});
	Options options = Hidden("", SECRET_FILE, Face::Headset);
	options.report  = folder;
	SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_PANEL", "file", true);
	CHECK(w.app.Begin(options, w.error));
	SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "KYTYLINK_PANEL");
	const auto report = [&] { return Read(file); };
	const auto says   = [&](const char* what) { return report().find(what) != std::string::npos; };
	CHECK(says("rates to choose from: 72 80 90 120\n") && says("  started\n") && says("Made-up headset by Made-up runtime"));

	// It says that it crashed, and where that is written.
	w.Step();
	CHECK(w.app.ThePages().Asked() == Question::Problem && w.app.Data().State().problem == Problem::Crashed);
	CHECK(w.app.Data().State().problem_note.ends_with("report-before.txt") && Read(folder / "report-before.txt").ends_with("signal 11\n"));
	CHECK(w.Press(Act::Answer) && w.app.ThePages().Asked() == Question::None);

	// By what the title's numbers are read, by a file that somebody puts beside the report while the app runs, and which was asked for at the start.
	const char* const USUAL = "a title's pictures are read by gamma 2.2, and the eyes of a VR title in the PS VR2's colours";
	const char* const OTHER = "a title's pictures are read as sRGB";
	CHECK(says(USUAL) && !says(OTHER) && says("KYTYLINK_PANEL=file: a file"));
	std::ofstream(folder / "panel") << "0\n";
	CHECK(w.Until([&] { return says(OTHER); }));
	std::filesystem::remove(folder / "panel");

	// While it is found out how the card unpacks best the pages go on, and then nothing is drawn as long as nothing changes. It is measured as fast as it is
	// when a title plays.
	CHECK(w.app.TheScreen().Figures().looks && w.headset.Level() == XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT && w.headset.Rate() == 72);
	CHECK(w.Until([&] { return says("pictures are unpacked by "); }, HANG_US) && says("unpacking by compute: right") && says("unpacking by fragment: right"));
	w.For(300000);
	uint32_t drawn = w.headset.Drawn();
	uint32_t shown = w.headset.Pictures();
	w.For(300000);
	CHECK(w.headset.Drawn() == drawn && w.headset.Pictures() > shown + 10 && w.headset.Layers().size() >= 1);
	CHECK(w.headset.Rate() == 72 && w.headset.Level() == XR_PERF_SETTINGS_LEVEL_SUSTAINED_LOW_EXT);
	const auto missed = w.app.TheScreen().Figures().missed;
	w.headset.PassOver(3);
	w.For(100000);
	CHECK(w.app.TheScreen().Figures().missed >= missed + 2);

	// The title: more is asked of it, and a rate of which the title's is a whole part.
	w.sends                 = true;
	const std::string host  = w.app.Data().AddSystem(AddressText(w.host.Door(0)).data());
	const auto        plays = [&] { return w.app.ThePages().Alone() && w.app.TitleHasPads() && w.headset.Layers().size() == 1 && w.headset.Layers()[0].around; };
	w.app.Data().Connect(host);
	CHECK(w.Until(plays, HANG_US));
	const uint32_t rate = w.app.Status().agreed.rate;
	std::printf("agreed: %u pictures in 1000 s; the headset has %.0f\n", rate, static_cast<double>(w.headset.Rate()));
	CHECK(w.headset.Rate() == 120 && w.headset.Level() == XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT);

	// It is taken off and the system puts the app away: the host is told goodbye. Both come back.
	w.headset.TakeOff();
	SystemSays(SDL_EVENT_DID_ENTER_BACKGROUND);
	CHECK(w.Until([&] { return w.app.Status().link == LinkStep::None && !w.headset.IsRunning(); }, HANG_US) && w.app.Data().State().problem == Problem::None);
	w.For(300000);
	w.headset.PutOn();
	SystemSays(SDL_EVENT_WILL_ENTER_FOREGROUND);
	CHECK(w.Until(plays, HANG_US) && w.headset.Rate() == 120);

	// The player asks for a report, from the settings.
	w.app.Data().ShowPages();
	CHECK(w.Until([&] { return w.IsAt(Page::Library); }, HANG_US) && w.headset.Rate() == 72 && w.headset.Level() == XR_PERF_SETTINGS_LEVEL_SUSTAINED_LOW_EXT);
	w.For(500000);
	CHECK(w.Press(Act::GoTo, static_cast<int>(Page::Settings)) && w.IsAt(Page::Settings));
	w.headset.Stick(1, 0, -1); // to the end of the page
	w.For(700000);
	w.headset.Stick(1, 0, 0);
	CHECK(w.Press(Act::MakeReport));
	w.For(50000);
	CHECK(w.app.Data().State().reporting && w.headset.Level() == XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT);
	CHECK(w.Until([&] { return !w.app.Data().State().reporting; }, HANG_US) && says("step: a new report\n") && says("  made\n"));
	CHECK(w.app.Data().State().report.ends_with("report.txt"));
	w.app.Data().Continue();
	CHECK(w.Until(plays, HANG_US)); // also when the way of unpacking was looked at meanwhile
	CHECK(w.headset.Rate() == 120);
	w.app.End();
	CHECK(w.headset.Rate() == 72); // as it was before us
	const std::string all = report();
	std::printf("---- the report\n%s----\n", all.c_str());
	CHECK(all.ends_with("  the end\n") && all.find("127.0.0.1") == std::string::npos && all.find("put away") != std::string::npos && all.find("both eyes") != std::string::npos);
	const char* const owner = SDL_getenv(
#ifdef _WIN32
	    "USERNAME");
#else
	    "USER");
#endif
	CHECK(owner == nullptr || *owner == '\0' || all.find(owner) == std::string::npos);

	std::filesystem::remove_all(folder);
}

// The screen of the system, where the code is.
class CodeScreen final: public PairingScreen {
public:
	void ShowCode(const char* code, const char*, uint32_t) override {
		const std::lock_guard lock(m_mutex);
		m_code = code;
	}
	void TakeAway(CodeGone) override {
		const std::lock_guard lock(m_mutex);
		m_code.clear();
	}
	void Paired(const KnownDevice&) override {}
	void Unpaired(const KnownDevice&) override {}

	std::string Code() {
		const std::lock_guard lock(m_mutex);
		return m_code;
	}

private:
	std::mutex  m_mutex;
	std::string m_code;
};

// The first start in a headset that is alone, without any file from elsewhere: the system is found, and its code typed by the ray, by the buttons and by a
// keyboard. To see the code the player takes the headset off.
void Pairs(MadeUpCoder& coder) {
	const auto folder = std::filesystem::absolute(OwnName("headset-tests-pairing"));
	std::filesystem::remove_all(folder);
	std::filesystem::create_directories(folder / "app");
	{
		Error       error;
		CodeScreen  screen;
		HostPairing pairing;
		CHECK(pairing.Begin({folder / "key", folder / "devices"}, "System", screen, error));
		Whole     w(coder, {}, {.stops = true, .rate = 90}, &pairing);
		Announcer announcer;
		CHECK(announcer.Begin({.key = pairing.Shown(), .name = {'S', 'y', 's', 't', 'e', 'm'}, .port = w.host.Door(0).port, .only = Address::Loopback(Family::V4, 0)}, error));
		Options options = Hidden("", "", Face::Headset);
		options.keys    = folder / "app";
		options.asks_at = AddressText(announcer.Local()).data();
		options.report  = folder;
		CHECK(w.app.Begin(options, w.error));
		const auto system  = [&] { const auto& all = w.app.Data().State().systems; return all.size() == 1 ? all[0] : SystemInfo {}; };
		const auto pairs   = [&] { return w.app.Data().State().pairing; };
		std::string last;
		const auto  code_is_there = [&] { return w.IsAt(Page::Code) && screen.Code().size() == 6 && screen.Code() != last; };
		CHECK(w.Until([&] { return !system().id.empty(); }) && !system().paired && w.app.Data().State().may_pair);
		w.For(100000); // (the page as it is with the system on it)
		CHECK(w.Press(Act::PickBox) && w.Until(code_is_there));
		last = screen.Code();

		w.headset.TakeOff();
		SystemSays(SDL_EVENT_DID_ENTER_BACKGROUND);
		w.For(SECOND_US);
		CHECK(!w.headset.IsRunning() && screen.Code() == last); // it is still good
		w.headset.PutOn();
		SystemSays(SDL_EVENT_WILL_ENTER_FOREGROUND);
		CHECK(w.Until([&] { return w.IsSeen(); }) && w.IsAt(Page::Code));

		const auto wrong = [&] { std::string code = last; code[5] = code[5] == '9' ? '0' : static_cast<char>(code[5] + 1); return code; };
		// The ray, on the keys of the page.
		for (const char c: wrong()) {
			CHECK(w.Press(Act::Type, c));
		}
		CHECK(w.Press(Act::Enter) && w.Until([&] { return pairs() == PairingStep::WrongCode; }) && w.Until(code_is_there));
		last = screen.Code();
		// The buttons, from key to key.
		const auto on = [&] {
			const auto& pages = w.app.ThePages();
			return pages.Focus() >= 0 ? pages.Elements()[static_cast<size_t>(pages.Focus())] : Element {};
		};
		const auto place = [](const Element& e) { // of a key, across and down
			const int k = e.act == Act::Enter ? 11 : e.which == '\b' ? 9 : e.which == '0' ? 10 : e.which - '1';
			return std::pair {k % 3, k / 3};
		};
		const auto go = [&](char c) {
			Element there;
			there.which   = c;
			const auto to = place(there);
			for (int i = 0; i < 12 && !(on().act == Act::Type && on().which == c); i++) {
				const auto from   = place(on());
				const bool across = to.second == from.second || (to.second == 3 && from.first != to.first); // (beside the 0 are other keys)
				w.Tap(across ? from.first < to.first ? "left/input/dpad_right/click" : "left/input/dpad_left/click"
				             : from.second < to.second ? "left/input/dpad_down/click" : "left/input/dpad_up/click");
			}
			return on().act == Act::Type && on().which == c;
		};
		for (size_t i = 0; i < 2; i++) { // they point at nothing
			w.headset.Hold(i, Upright(3, {0.2f, 1.3f, -0.3f}));
		}
		w.For(500000);
		for (const char c: wrong()) {
			CHECK(go(c));
			w.Tap("right/input/a/click");
		}
		w.For(500000);
		CHECK(on().act == Act::Enter);
		w.Tap("right/input/a/click");
		CHECK(w.Until([&] { return pairs() == PairingStep::WrongCode && w.app.Data().State().wrong_codes == 2; }) && w.Until(code_is_there));
		last = screen.Code();
		// A keyboard: this time it is right.
		const auto type = [](SDL_Scancode key) {
			for (const bool down: {true, false}) {
				SDL_Event e    = {};
				e.type         = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
				e.key.scancode = key;
				e.key.key      = SDL_GetKeyFromScancode(key, SDL_KMOD_NONE, true);
				e.key.down     = down;
				SDL_PushEvent(&e);
			}
		};
		w.For(500000);
		for (const char c: last) {
			type(c == '0' ? SDL_SCANCODE_0 : static_cast<SDL_Scancode>(SDL_SCANCODE_1 + (c - '1')));
		}
		w.For(500000);
		type(SDL_SCANCODE_RETURN);
		CHECK(w.Until([&] { return system().paired; }) && pairing.Devices().size() == 1 && w.IsAt(Page::Systems));

		// It connects, and plays. Then the headset is alone with what it has kept.
		w.sends = true;
		const auto plays = [&] { return w.app.ThePages().Alone() && w.headset.Layers().size() == 1 && w.headset.Layers()[0].around; };
		CHECK(w.Press(Act::PickBox) && w.Until(plays));
		w.app.End();
		const std::string report = Read(folder / "report.txt");
		CHECK(report.find("systems: 1 there, 0 paired\n") != std::string::npos && report.find("systems: 1 there, 1 paired\n") != std::string::npos);
		CHECK(report.find("pairing: wrong code\n") != std::string::npos && report.find("System\n") == std::string::npos && report.find("127.0.0.1") == std::string::npos);
		CHECK(w.app.Begin(options, w.error) && w.Until([&] { return system().paired && system().here; }));
		w.For(100000);
		CHECK(w.Press(Act::PickBox) && w.Until(plays));
	}
	std::filesystem::remove_all(folder);
}

// What the left eye sees, as files to look at.
void Photographs(MadeUpCoder& coder, const std::string& folder, bool plain) {
	const auto kept = std::filesystem::absolute(OwnName("headset-tests-pictures"));
	std::filesystem::create_directories(kept / "app");
	{
		Error       error;
		CodeScreen  screen;
		HostPairing pairing;
		CHECK(pairing.Begin({kept / "key", kept / "devices"}, "Living room", screen, error));
		using Models = MadeUpHeadset::Wish::Models;
		Whole      w(coder, {}, {.eye_width = 1600, .eye_height = 1600, .rate = 90, .models = plain ? Models::None : Models::Moving, .aim = {{0, 0, 0, 1}, {0, 0, -0.06f}}}, &pairing);
		Announcer  announcer;
		const auto save = [&](const char* name) {
			w.For(300000);
			Save(w.headset.See(0, 1200, 1200), folder + "/" + name + ".png");
		};
		AnnouncerSettings settings {.key = pairing.Shown(), .port = w.host.Door(0).port, .only = Address::Loopback(Family::V4, 0)};
		std::snprintf(settings.name.data(), settings.name.size(), "Living room");
		CHECK(announcer.Begin(settings, error));
		Options options = Hidden("", "", Face::Headset);
		options.keys    = kept / "app";
		options.asks_at = AddressText(announcer.Local()).data();
		options.report  = kept;
		CHECK(w.app.Begin(options, w.error));
		const auto paired = [&] { const auto& all = w.app.Data().State().systems; return all.size() == 1 && all[0].paired; };
		CHECK(w.Until([&] { return w.app.Data().State().systems.size() == 1; }));
		w.For(100000);
		w.PointAt(0.5f, 0.35f);
		save("1-systems");
		CHECK(w.Press(Act::PickBox) && w.Until([&] { return w.IsAt(Page::Code) && screen.Code().size() == 6; }));
		const std::string code = screen.Code();
		for (size_t i = 0; i < code.size(); i++) {
			w.Press(Act::Type, code[i]);
			i == 2 ? save("2-code") : void();
		}
		CHECK(w.Press(Act::Enter) && w.Until(paired));
		w.For(100000);
		save("3-paired");
		w.Press(Act::PickBox);
		CHECK(w.Until([&] { return w.app.Status().link == LinkStep::Connected && w.app.ThePages().Where() == Page::Library; }));
		w.PointAt(0.4f, 0.4f);
		save("4-library");
		w.headset.Head({{-0.1736482f, 0, 0, 0.9848078f}, {0, 1.6f, 0}}); // the head bends down to them
		save("4-looking-down");
		w.headset.Head(Upright(0, {0, 1.6f, 0}));
		w.Press(Act::GoTo, static_cast<int>(Page::Settings));
		w.PointAt(0.7f, 0.55f);
		save("5-settings");
		w.sends = true;
		CHECK(w.Until([&] { return w.app.TitleHasPads(); }));
		save("6-both-eyes");
		const MadeUpMenu menu;
		w.Until([&] { return w.host.SetOverlay(menu.Whole(true)) != OverlayTaken::Later; }, SECOND_US);
		save("7-menu");
		w.app.Data().OpenPanel();
		w.For(300000);
		w.PointAt(0.55f, 0.6f);
		save("8-panel-in-3d");
		w.app.Data().Continue();
		w.flat = true;
		w.host.Offer(w.Gives());
		CHECK(w.Until([&] { return !w.headset.Layers().empty() && !w.headset.Layers()[0].around; }));
		save("9-flat-with-menu");
		w.host.SendAway({.reason = CloseReason::TitleEnded});
		CHECK(w.Until([&] { return w.app.ThePages().Asked() == Question::Problem; }, 3 * SECOND_US));
		w.PointAt(0.5f, 0.6f);
		save("10-ended");
	}
	std::filesystem::remove_all(kept);
}

// Against a host in another program, some seconds.
int Against(const char* address, const char* secret, const std::string& folder) {
	MadeUpHeadset headset({.rate = 90});
	AppWindow     app(MadeUpHeadset::Way());
	Error         error;
	headset.Head(Upright(0, {0, 1.6f, 0}));
	headset.Hold(0, Pose {{0, 0, 0, 1}, {-0.2f, 1.3f, -0.3f}});
	headset.Hold(1, Pose {{0, 0, 0, 1}, {0.2f, 1.3f, -0.3f}});
	if (!app.Begin(Hidden(address, secret, Face::Headset), error)) {
		std::printf("%s\n", error.Text());
		return 1;
	}
	const auto until = [&](const std::function<bool()>& is_so, uint64_t most_us) {
		for (const uint64_t end = NowUs() + most_us; !is_so();) {
			if (NowUs() > end || !app.Step(error)) {
				return false;
			}
		}
		return true;
	};
	CHECK(until([&] { return app.TitleHasPads() && headset.Layers().size() == 1; }, 90 * SECOND_US));
	const auto     before = app.Pictures();
	const uint32_t shown  = headset.Pictures();
	until([] { return false; }, 5 * SECOND_US);
	const auto after = app.Pictures();
	std::printf("5 s: %llu pictures of the title, %llu with holes, %llu passed over; the headset got %u; unpacked in %u us, drawn in %u\n",
	            static_cast<unsigned long long>(after.taken - before.taken), static_cast<unsigned long long>(after.holes - before.holes),
	            static_cast<unsigned long long>(after.passed - before.passed), headset.Pictures() - shown, app.TheScreen().Figures().decode_us, app.TheScreen().Figures().draw_us);
	Save(headset.See(0, 1000, 1000), folder + "/against-left.png");
	Save(headset.See(1, 1000, 1000), folder + "/against-right.png");
	headset.Set("right/input/menu/click", 1); // the host opens its menu
	until([] { return false; }, 100000);
	headset.Set("right/input/menu/click", 0);
	CHECK(until([&] { return headset.Layers().size() == 2; }, 3 * SECOND_US));
	Save(headset.See(0, 1000, 1000), folder + "/against-menu.png");
	headset.TakeShakes();
	headset.Set("right/input/a/click", 1); // and shakes
	CHECK(until([&] { return !headset.TakeShakes().empty(); }, SECOND_US));
	app.End();
	CHECK(headset.Broken().empty());
	return Result();
}

} // namespace

int main(int argc, char** argv) {
	NoErrorWindows();
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	if (argc == 5 && std::strcmp(argv[1], "against") == 0) {
		return Against(argv[2], argv[3], argv[4]);
	}
	Places();
	Drives();
	Tables();
	Trackpads();
	Small();
	Rates();
	Sizes();
	Software();
	Grips();
	Speeds();
	Bounds();
	Buttons();
	MadeUpCoder coder;
	{
		MadeUpHeadset headset({});
		MadeUpFeed    feed;
		Error         error;
		const auto    screen = MakeHeadsetScreen(MadeUpHeadset::Way());
		if (!coder.Begin() || !screen->Begin(nullptr, feed, error)) {
			std::printf("skipped: %s\n", error.Any() ? error.Text() : "no graphics card can code");
			return g_failed == 0 ? 77 : 1;
		}
		std::printf("%s\n", screen->Figures().card);
	}
	SessionSecret secret;
	MakeSecret(secret);
	if (argc >= 3 && std::strcmp(argv[1], "pictures") == 0) {
		Photographs(coder, argv[2], argc > 3 && std::strcmp(argv[3], "plain") == 0);
	} else if (argc == 3 && std::strcmp(argv[1], "sharp") == 0) {
		const FinePicture letters(coder, 2000, 1728, 2160);
		for (const char* const wish: {"plain", "100", "125", "150", "200"}) {
			Save(letters.See(coder, wish, 1, 40).seen, std::string(argv[2]) + "/sharp-" + wish + ".png");
		}
	} else if (argc == 2 && std::strcmp(argv[1], "runtime") == 0) {
		Refusals(coder);
		RuntimeTold(coder);
	} else if (argc == 2 && std::strcmp(argv[1], "seats") == 0) {
		Seats(coder);
		Recentres(coder);
	} else if (argc == 2 && std::strcmp(argv[1], "hands") == 0) {
		Hands(coder);
		EachPlace(coder);
		Kinds(coder);
		OtherHands(coder);
		Refusals(coder);
		Wands(coder, secret);
	} else if (argc == 2 && std::strcmp(argv[1], "pages") == 0) {
		PointerMoves(coder, secret);
		InTheHeadset(coder, secret);
		Standalone(coder, secret);
	} else if (argc == 2 && std::strcmp(argv[1], "window") == 0) {
		SteamVrsMenu(coder, secret);
		ForATitle(coder, secret);
		AtTheWindow(coder, secret, {.rate = 90});
		AtTheWindow(coder, secret, {.stops = true, .rate = 90});
	} else if (argc == 2 && std::strcmp(argv[1], "menu") == 0) {
		Menu(coder);
		FiguresAtHand(coder);
		FiguresInView(coder);
		FiguresMoved(coder);
	} else if (argc == 2 && std::strcmp(argv[1], "colours") == 0) { // these alone
		Colours(coder);
		PictureTest(coder);
		PictureTestByOption(coder, secret);
		Fine(coder);
		Brighter(coder);
		Hdr(coder);
		HdrAndTheWindow(coder);
		FlatLight(coder);
		Panel(coder);
	} else {
		FlatPicture(coder);
		BothEyes(coder);
		Colours(coder);
		PictureTest(coder);
		Fine(coder);
		Brighter(coder);
		Hdr(coder);
		HdrAndTheWindow(coder);
		FlatLight(coder);
		Panel(coder);
		Menu(coder);
		FiguresAtHand(coder);
		FiguresInView(coder);
		FiguresMoved(coder);
		g_folder = FolderForFragment("headset-tests-fragment"); // PyroWave's other way of unpacking
		FlatPicture(coder);
		BothEyes(coder);
		Colours(coder);
		Fine(coder);
		Brighter(coder);
		Hdr(coder);
		Panel(coder);
		std::filesystem::remove_all(g_folder);
		g_folder.clear();
		Seats(coder);
		Recentres(coder);
		TurnedOut(coder);
		Troubles(coder);
		Lacks(coder);
		SlowDisplay(coder);
		Sharp(coder);
		ThinLines(coder);
		Hands(coder);
		EachPlace(coder);
		Kinds(coder);
		OtherHands(coder);
		Refusals(coder);
		RuntimeTold(coder);
		Faces(secret);
		PictureTestByOption(coder, secret);
		Standalone(coder, secret);
		Pairs(coder);
		PointerMoves(coder, secret);
		InTheHeadset(coder, secret);
		Wands(coder, secret);
		SteamVrsMenu(coder, secret);
		ForATitle(coder, secret);
		AtTheWindow(coder, secret, {.rate = 90});
		AtTheWindow(coder, secret, {.stops = true, .rate = 90});
		const uint64_t seconds = argc == 3 && std::strcmp(argv[1], "storm") == 0 ? std::strtoull(argv[2], nullptr, 10) : 4;
		Storm(coder, secret, seconds, false);
		Storm(coder, secret, seconds, true);
		ComingAndGoing(coder, secret, seconds * 2);
	}
	std::filesystem::remove(SECRET_FILE);
	return Result();
}
