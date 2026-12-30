#ifndef KYTYLINK_APP_HEADSET_MATRIX_H_
#define KYTYLINK_APP_HEADSET_MATRIX_H_

#include "app/headset/poses.h"

#include <array>
#include <cstddef>

namespace KytyLink {

// Turned, stretched and moved: three rows of four, for a column whose last number is 1.
using Matrix = std::array<float, 12>;

inline constexpr Matrix SAME = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};

// First `b`, then `a`.
inline Matrix Times(const Matrix& a, const Matrix& b) {
	Matrix c = {};
	for (size_t row = 0; row < 3; row++) {
		for (size_t column = 0; column < 4; column++) {
			c[row * 4 + column] = a[row * 4] * b[column] + a[row * 4 + 1] * b[4 + column] + a[row * 4 + 2] * b[8 + column] + (column == 3 ? a[row * 4 + 3] : 0);
		}
	}
	return c;
}

inline Vector3 Moved(const Matrix& m, const Vector3& v) {
	return {m[0] * v[0] + m[1] * v[1] + m[2] * v[2] + m[3], m[4] * v[0] + m[5] * v[1] + m[6] * v[2] + m[7], m[8] * v[0] + m[9] * v[1] + m[10] * v[2] + m[11]};
}

// Of a surface's direction, not of length 1. A stretched surface leans the other way: that is what the cofactors are for.
inline Vector3 Leaning(const Matrix& m, const Vector3& v) {
	return {(m[5] * m[10] - m[6] * m[9]) * v[0] + (m[6] * m[8] - m[4] * m[10]) * v[1] + (m[4] * m[9] - m[5] * m[8]) * v[2],
	        (m[2] * m[9] - m[1] * m[10]) * v[0] + (m[0] * m[10] - m[2] * m[8]) * v[1] + (m[1] * m[8] - m[0] * m[9]) * v[2],
	        (m[1] * m[6] - m[2] * m[5]) * v[0] + (m[2] * m[4] - m[0] * m[6]) * v[1] + (m[0] * m[5] - m[1] * m[4]) * v[2]};
}

// Below 0: it is a mirror as well.
inline float Volume(const Matrix& m) {
	return m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
}

inline Matrix Of(const std::array<float, 4>& orientation, const Vector3& position, const Vector3& stretched = {1, 1, 1}) {
	const Vector3 x = Turned(orientation, {stretched[0], 0, 0});
	const Vector3 y = Turned(orientation, {0, stretched[1], 0});
	const Vector3 z = Turned(orientation, {0, 0, stretched[2]});
	return {x[0], y[0], z[0], position[0], x[1], y[1], z[1], position[1], x[2], y[2], z[2], position[2]};
}

inline Matrix Of(const Pose& pose) {
	return Of(pose.orientation, pose.position);
}

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_MATRIX_H_
