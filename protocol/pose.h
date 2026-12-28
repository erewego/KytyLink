#ifndef KYTYLINK_PROTOCOL_POSE_H_
#define KYTYLINK_PROTOCOL_POSE_H_

#include "protocol/bytes.h"

#include <array>

namespace KytyLink {

// Where something is and how it is turned: metres, right-handed, +y up, -z forward.
struct Pose {
	std::array<float, 4> orientation = {0, 0, 0, 1}; // x, y, z, w; of length 1
	std::array<float, 3> position    = {};

	bool operator==(const Pose&) const = default;
};

// The left eye's field of view as tangents, "out" towards the temple; the right eye mirrors it. All 0: not known.
struct Lenses {
	float out          = 0;
	float in           = 0;
	float top          = 0;
	float bottom       = 0;
	float eye_offset_m = 0; // from the middle between the eyes to one of them

	bool operator==(const Lenses&) const = default;
};

// Every number is finite and can be what it says it is.
bool IsRight(const Pose& pose);
bool IsRight(const Lenses& lenses);
bool IsWithin(const float& value, float least, float most); // false also for what is not a number, whatever the compiler is told about those
bool IsDirection(const std::array<float, 3>& v);     // of length 1

void   WritePose(const Pose& pose, ByteWriter& w);
Pose   ReadPose(ByteReader& r);
void   WriteLenses(const Lenses& lenses, ByteWriter& w);
Lenses ReadLenses(ByteReader& r);

} // namespace KytyLink

#endif // KYTYLINK_PROTOCOL_POSE_H_
