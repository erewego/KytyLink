#include "app/headset/poses.h"

#include <algorithm>
#include <cmath>

namespace KytyLink {

namespace {

constexpr float LEAST_AHEAD = 0.2f; // of a look's length 1, along the floor

Vector3 Less(const Vector3& a, const Vector3& b) {
	return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

float Dot(const Vector3& a, const Vector3& b) {
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Vector3 Cross(const Vector3& a, const Vector3& b) {
	return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

Vector3 Scaled(const Vector3& a, float by) {
	return {a[0] * by, a[1] * by, a[2] * by};
}

float Length(const Vector3& a) {
	return std::sqrt(Dot(a, a));
}

// Of the three directions that a pose turns x, y and z to. By way of its greatest number, so that none is divided by nearly nothing.
std::array<float, 4> FromAxes(const Vector3& x, const Vector3& y, const Vector3& z) {
	const std::array<float, 4> squares  = {1 + x[0] - y[1] - z[2], 1 - x[0] + y[1] - z[2], 1 - x[0] - y[1] + z[2], 1 + x[0] + y[1] + z[2]}; // each times 4
	const auto                 greatest = static_cast<size_t>(std::max_element(squares.begin(), squares.end()) - squares.begin());
	const float                twice    = std::sqrt(squares[greatest]);
	const float                part     = 0.5f / twice;
	const float                xy = x[1] + y[0], yz = y[2] + z[1], zx = z[0] + x[2];
	const float                wx = y[2] - z[1], wy = z[0] - x[2], wz = x[1] - y[0];
	switch (greatest) {
		case 0: return {twice / 2, xy * part, zx * part, wx * part};
		case 1: return {xy * part, twice / 2, yz * part, wy * part};
		case 2: return {zx * part, yz * part, twice / 2, wz * part};
		default: return {wx * part, wy * part, wz * part, twice / 2};
	}
}

} // namespace

Vector3 Turned(const std::array<float, 4>& q, const Vector3& v) {
	const Vector3 axis = {q[0], q[1], q[2]};
	const Vector3 t    = Scaled(Cross(axis, v), 2);
	const Vector3 u    = Cross(axis, t);
	return {v[0] + q[3] * t[0] + u[0], v[1] + q[3] * t[1] + u[1], v[2] + q[3] * t[2] + u[2]};
}

Pose Joined(const Pose& a, const Pose& b) {
	const auto&   q = a.orientation;
	const auto&   r = b.orientation;
	const Vector3 p = Turned(q, b.position);
	return {{q[3] * r[0] + q[0] * r[3] + q[1] * r[2] - q[2] * r[1], q[3] * r[1] - q[0] * r[2] + q[1] * r[3] + q[2] * r[0],
	         q[3] * r[2] + q[0] * r[1] - q[1] * r[0] + q[2] * r[3], q[3] * r[3] - q[0] * r[0] - q[1] * r[1] - q[2] * r[2]},
	        {a.position[0] + p[0], a.position[1] + p[1], a.position[2] + p[2]}};
}

Pose Inverse(const Pose& a) {
	const std::array<float, 4> back = {-a.orientation[0], -a.orientation[1], -a.orientation[2], a.orientation[3]};
	return {back, Turned(back, Scaled(a.position, -1))};
}

Vector3 TurnBetween(const Pose& from, const Pose& to) {
	const auto  q      = Joined({to.orientation, {}}, Inverse({from.orientation, {}})).orientation;
	const float sine   = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
	const float side   = q[3] < 0 ? -1.0f : 1.0f;
	const float length = sine > 1e-6f ? 2 * std::atan2(sine, side * q[3]) / sine * side : 0;
	return {q[0] * length, q[1] * length, q[2] * length};
}

float Heading(const std::array<float, 4>& orientation) {
	const Vector3 ahead = Turned(orientation, {0, 0, -1});
	return std::hypot(ahead[0], ahead[2]) > LEAST_AHEAD ? std::atan2(-ahead[0], -ahead[2]) : 0.0f;
}

Pose Upright(float heading, const Vector3& position) {
	return {{0, std::sin(heading / 2), 0, std::cos(heading / 2)}, position};
}

Pose Along(const Vector3& from, const Vector3& to, const Vector3& eye, float& length) {
	const Vector3 way    = Less(to, from);
	const Vector3 middle = Scaled({from[0] + to[0], from[1] + to[1], from[2] + to[2]}, 0.5f);
	length               = Length(way);
	if (length < 1e-4f) {
		length = 0;
		return {{0, 0, 0, 1}, middle};
	}
	const Vector3 y     = Scaled(way, 1 / length);
	const Vector3 to_us = Less(eye, middle);
	Vector3       x     = Cross(y, to_us);
	if (Length(x) < 1e-4f * std::max(1.0f, Length(to_us))) { // it points at the eye: any side will do
		x = Cross(y, std::abs(y[0]) < 0.9f ? Vector3 {1, 0, 0} : Vector3 {0, 1, 0});
	}
	x = Scaled(x, 1 / Length(x));
	return {FromAxes(x, y, Cross(x, y)), middle};
}

} // namespace KytyLink
