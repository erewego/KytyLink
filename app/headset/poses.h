#ifndef KYTYLINK_APP_HEADSET_POSES_H_
#define KYTYLINK_APP_HEADSET_POSES_H_

#include "protocol/pose.h"

#include <array>

namespace KytyLink {

using Vector3 = std::array<float, 3>;

// The turn that turns x, y and z to these three directions, each of length 1 and upright to the others. By way of its greatest number, so that none is divided by nearly nothing.
std::array<float, 4> FromAxes(const Vector3& x, const Vector3& y, const Vector3& z);
Vector3 Turned(const std::array<float, 4>& orientation, const Vector3& v);
// `b` is given as `a` sees it: the same as seen from where `a` is given.
Pose Joined(const Pose& a, const Pose& b);
// What `a` is given in, as `a` sees it.
Pose Inverse(const Pose& a);
// From one to the other, as a turn about the axes that both are given in, in radians: the shorter way round.
Vector3 TurnBetween(const Pose& from, const Pose& to);
// How far it is turned to the left about the upright, in radians. A look almost straight up or down has no such direction: 0.
float Heading(const std::array<float, 4>& orientation);
Pose  Upright(float heading, const Vector3& position);
// From one point to another, as a plane that is `length` high along that way and shows its front to `eye` as well as it can.
Pose Along(const Vector3& from, const Vector3& to, const Vector3& eye, float& length);

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_POSES_H_
