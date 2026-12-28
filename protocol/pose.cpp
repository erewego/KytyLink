#include "protocol/pose.h"

namespace KytyLink {

namespace {
constexpr float FAR_AWAY_M = 1000;
constexpr float MOST_TAN   = 100; // 89.4 degrees to one side

template <size_t N>
bool HasLengthOne(const std::array<float, N>& v) {
	float sum = 0;
	for (const float& x: v) {
		sum += IsWithin(x, -2, 2) ? x * x : 100;
	}
	return IsWithin(sum, 0.9f, 1.1f);
}
} // namespace

bool IsWithin(const float& value, float least, float most) {
	constexpr uint32_t ENDLESS = 0x7f800000u; // these bits all set: endless, or not a number
	return (FloatBits(value) & ENDLESS) != ENDLESS && value >= least && value <= most;
}

bool IsDirection(const std::array<float, 3>& v) {
	return HasLengthOne(v);
}

bool IsRight(const Pose& pose) {
	bool near = true;
	for (const float& x: pose.position) {
		near = near && IsWithin(x, -FAR_AWAY_M, FAR_AWAY_M);
	}
	return near && HasLengthOne(pose.orientation);
}

bool IsRight(const Lenses& lenses) {
	return IsWithin(lenses.out, 0, MOST_TAN) && IsWithin(lenses.in, 0, MOST_TAN) && IsWithin(lenses.top, 0, MOST_TAN) &&
	       IsWithin(lenses.bottom, 0, MOST_TAN) && IsWithin(lenses.eye_offset_m, 0, 1);
}

void WritePose(const Pose& pose, ByteWriter& w) {
	for (const float x: pose.orientation) {
		w.F32(x);
	}
	for (const float x: pose.position) {
		w.F32(x);
	}
}

Pose ReadPose(ByteReader& r) {
	Pose pose;
	for (float& x: pose.orientation) {
		r.F32(x);
	}
	for (float& x: pose.position) {
		r.F32(x);
	}
	return pose;
}

void WriteLenses(const Lenses& lenses, ByteWriter& w) {
	for (const float x: {lenses.out, lenses.in, lenses.top, lenses.bottom, lenses.eye_offset_m}) {
		w.F32(x);
	}
}

Lenses ReadLenses(ByteReader& r) {
	Lenses lenses;
	for (float* x: {&lenses.out, &lenses.in, &lenses.top, &lenses.bottom, &lenses.eye_offset_m}) {
		r.F32(*x);
	}
	return lenses;
}

} // namespace KytyLink
