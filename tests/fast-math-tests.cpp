// The checks of floats that come from the network, built with -ffast-math as an emulator may be: then the compiler takes every number to be
// finite. So the bad ones are only ever bits here.
#include "protocol/headsetState.h"
#include "protocol/pads.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace KytyLink;

namespace {

constexpr std::array<uint32_t, 6> BAD {0x7fc00000u, 0xffc00000u, 0x7f800001u, 0x7fffffffu, 0x7f800000u, 0xff800000u}; // four that are no numbers, and both endless ones

int g_wrong = 0;

// `floats`: where they stand in `good`.
template <typename T, typename Write, typename Read>
void Refuses(const char* name, T& good, const std::vector<float*>& floats, Write write, Read read) {
	std::vector<uint8_t> bytes(2000), out(2000);
	const size_t         size = write(good, std::span<uint8_t>(bytes));
	T                    back {};
	int                  wrong = size != 0 && read(std::span<const uint8_t>(bytes).first(size), back) && back == good ? 0 : 1;
	int                  tried = 0;
	for (float* f: floats) {
		uint32_t right = 0;
		std::memcpy(&right, f, sizeof(right));
		for (const uint32_t bad: BAD) {
			std::memcpy(f, &bad, sizeof(bad));
			wrong += write(good, std::span<uint8_t>(out)) != 0 ? 1 : 0;
			std::memcpy(f, &right, sizeof(right));
			for (size_t at = 0; at + sizeof(right) <= size; at++) {
				if (std::memcmp(&bytes[at], &right, sizeof(right)) == 0) {
					std::memcpy(&bytes[at], &bad, sizeof(bad));
					wrong += read(std::span<const uint8_t>(bytes).first(size), back) ? 1 : 0;
					std::memcpy(&bytes[at], &right, sizeof(right));
					tried++;
				}
			}
		}
	}
	wrong += tried < static_cast<int>(floats.size() * BAD.size()) ? 1 : 0;
	std::printf("  %-14s %3d bad ones, %d wrong\n", name, tried, wrong);
	g_wrong += wrong;
}

void AddPose(std::vector<float*>& floats, Pose& pose) {
	for (float& x: pose.orientation) {
		floats.push_back(&x);
	}
	for (float& x: pose.position) {
		floats.push_back(&x);
	}
}

} // namespace

int main() {
	const Pose pose {.orientation = {0.1f, 0.7f, -0.7f, 0.1f}, .position = {2.5f, 1.25f, -3.75f}};

	HeadsetState headset {.number = 1, .head = pose, .seat_in_room = pose, .hands = {pose, pose}, .aims = {pose, pose}, .gaze = std::array<float, 3> {0.6f, 0.05f, -0.8f},
	                      .lenses = Lenses {1.1f, 0.9f, 1.3f, 1.2f, 0.031f}};
	const auto   floats_of = [](HeadsetState& s) {
		std::vector<float*> floats {&s.lenses->out, &s.lenses->in, &s.lenses->top, &s.lenses->bottom, &s.lenses->eye_offset_m};
		for (Pose* p: {&*s.head, &*s.seat_in_room, &*s.hands[0], &*s.hands[1], &*s.aims[0], &*s.aims[1]}) {
			AddPose(floats, *p);
		}
		for (float& x: *s.gaze) {
			floats.push_back(&x);
		}
		return floats;
	};
	Refuses("headset state", headset, floats_of(headset), WriteHeadsetState, ReadHeadsetState);

	PadState            pad {.motion = PadState::Motion {.at_us = 1, .gyro = {0.5f, -0.25f, 0.125f}, .acceleration = {1.5f, 9.75f, -2.25f}}};
	std::vector<float*> motion;
	for (auto* part: {&pad.motion->gyro, &pad.motion->acceleration}) {
		for (float& x: *part) {
			motion.push_back(&x);
		}
	}
	Refuses("pad state", pad, motion, [](const PadState& s, std::span<uint8_t> out) { return WritePadState(s, out); }, [](std::span<const uint8_t> in, PadState& s) { return ReadPadState(in, s); });

	PadEffects effects {.haptics = {{{0.5f, 160}, {0.75f, 320}}}};
	Refuses("pad effects", effects, std::vector<float*> {&effects.haptics[0].strength, &effects.haptics[0].hz, &effects.haptics[1].strength, &effects.haptics[1].hz},
	                     WritePadEffects, ReadPadEffects);

	std::puts(g_wrong == 0 ? "all checks passed" : "checks FAILED");
	return g_wrong == 0 ? 0 : 1;
}
