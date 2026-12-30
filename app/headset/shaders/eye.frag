#version 450
#extension GL_GOOGLE_include_directive : require
#include "../../player/shaders/shown.glsl"
// One eye of the title's picture, or its flat one, from the planes that the decoder made. A title that draws foveated squeezes the edges of its eyes; the
// tables say for each column and row of the even picture where it lies in the eye. What is drawn on takes light and keeps it as the screen's numbers itself.
//
// Brightness goes through Catmull-Rom's filter, as in the window, but with few looks: each lies between pixels so that the card mixes them by the right shares.
// Colour has half the pixels and no edges that the eye would follow: one look.
layout(set = 0, binding = 0) uniform sampler2D plane_y;
layout(set = 0, binding = 1) uniform sampler2D plane_cb;
layout(set = 0, binding = 2) uniform sampler2D plane_cr;
layout(std430, set = 0, binding = 3) readonly buffer Tables { float place[]; };
layout(push_constant) uniform Push {
	vec4  colour;  // red from cr, green from cb and cr, blue from cb
	vec2  coded;   // the coded picture's size
	vec2  part;    // of what is shown of it here
	vec2  made;    // of what is drawn on
	float left;    // where that part begins
	int   first;   // of its places in `place`
	int   columns; // 0: evenly spaced already
	int   rows;
	int   way;     // RoomPipes::Way
	float noise;   // which pattern, from 1 on; 0: none
	float curve;   // the numbers to this power; 1: as they are
	int   hdr;     // 1: the picture's numbers are PQ, 2: those of what is drawn on, 4: the picture's are for a screen of gamma 2.2, 8: and for one with P3's colours
	float nits;    // of 1.0 of an SDR picture, in HDR; of white, for SDR that is made of an HDR picture here
};
const int PIXEL_FOR_PIXEL = 0, PLAIN = 1, SHARP = 2;
layout(location = 0) out vec4 result;
// Where it lies, 0 to 1, and how many times as wide the title drew it there as an even picture has it.
vec2 Look(int from, int count, float s) {
	float at = clamp(s * float(count) - 0.5, 0.0, float(count - 1));
	int   k  = min(int(at), count - 2);
	float a = place[from + k], b = place[from + k + 1];
	return vec2(mix(a, b, at - float(k)), (b - a) * float(count));
}
float Bright(vec2 at) {
	return textureLod(plane_y, (vec2(left, 0.0) + clamp(at, vec2(0.5), part - 0.5)) / coded, 0.0).x;
}
vec3 Coloured(float y, vec2 at) {
	// (A whole one from the edge, so that the other eye does not shine in.)
	vec2  there = (vec2(left, 0.0) + clamp(at, vec2(1.0), part - 1.0)) / coded;
	float cb = textureLod(plane_cb, there, 0.0).x - 0.5, cr = textureLod(plane_cr, there, 0.0).x - 0.5;
	return vec3(y + colour.x * cr, y - colour.y * cb - colour.z * cr, y + colour.w * cb);
}
// The filter as it is, 4 by 4 pixels, but for the four in the corners: they have next to no share.
float Exact(vec2 at) {
	vec2 low = floor(at - 0.5) + 0.5, f = at - low;
	vec2 a = f * (-0.5 + f * (1.0 - 0.5 * f)), b = 1.0 + f * f * (-2.5 + 1.5 * f), c = f * (0.5 + f * (2.0 - 1.5 * f)), d = f * f * (-0.5 + 0.5 * f);
	vec2 bc = b + c, middle = low + c / bc;
	float sum = bc.x * bc.y * Bright(middle) + a.x * bc.y * Bright(vec2(low.x - 1.0, middle.y)) + d.x * bc.y * Bright(vec2(low.x + 2.0, middle.y)) +
	            a.y * bc.x * Bright(vec2(middle.x, low.y - 1.0)) + d.y * bc.x * Bright(vec2(middle.x, low.y + 2.0));
	return sum / (bc.x * bc.y + (a.x + d.x) * bc.y + (a.y + d.y) * bc.x);
}
// Where several of the title's pixels fall on one here, the same as much wider: four looks for its middle and four for what it takes away around that. The
// numbers were tried, against small letters that were calculated for the display's own pixels.
float Wide(vec2 at, vec2 each) {
	vec2  near = 0.25 * each, far = 1.2 * each;
	float middle = Bright(at - near) + Bright(at + near) + Bright(at + vec2(near.x, -near.y)) + Bright(at + vec2(-near.x, near.y));
	float around = Bright(at - vec2(far.x, 0.0)) + Bright(at + vec2(far.x, 0.0)) + Bright(at - vec2(0.0, far.y)) + Bright(at + vec2(0.0, far.y));
	return 0.33 * middle - 0.08 * around;
}
// One way as it is and the other way much wider: what lies above, below and beside the middle of an eye that the title draws foveated. With the first filter alone thin lines there would come and go as they
// move under the pixels here, and with the second one the finer way would lose what it has.
float Mixed(vec2 at, vec2 each, vec2 fine) {
	float p = dot(at, fine), low = floor(p - 0.5) + 0.5, f = p - low;
	float a = f * (-0.5 + f * (1.0 - 0.5 * f)), c = f * (0.5 + f * (2.0 - 1.5 * f)), d = f * f * (-0.5 + 0.5 * f), bc = 1.0 - a - d;
	vec2  wide = (1.0 - fine) * at, near = 0.25 * each * (1.0 - fine), far = 1.2 * each * (1.0 - fine);
	vec2  middle = wide + fine * (low + c / bc), before = wide + fine * (low - 1.0), behind = wide + fine * (low + 2.0);
	return 0.58 * (bc * (Bright(middle - near) + Bright(middle + near)) + a * (Bright(before - near) + Bright(before + near)) + d * (Bright(behind - near) + Bright(behind + near))) -
	       0.08 * (Bright(middle - far) + Bright(middle + far));
}
// As it was once: four looks at all of it, spread over the pixel.
vec3 Plain() {
	vec3 sum = vec3(0.0);
	for (int i = 0; i < 4; i++) {
		vec2 s = (gl_FragCoord.xy - 0.25 + 0.5 * vec2(i & 1, i >> 1)) / made;
		if (columns > 1 && rows > 1) s = vec2(Look(first, columns, s.x).x, Look(first + columns, rows, s.y).x);
		sum += 0.25 * Coloured(Bright(s * part), s * part);
	}
	return sum;
}
vec3 Sharp() {
	vec2 s = gl_FragCoord.xy / made, each = part / made; // so many of the title's pixels each way for one here
	if (columns > 1 && rows > 1) {
		vec2 x = Look(first, columns, s.x), y = Look(first + columns, rows, s.y);
		s = vec2(x.x, y.x);
		each *= vec2(x.y, y.y);
	}
	vec2 at = s * part;
	bvec2 wide = greaterThan(each, vec2(1.25));
	return Coloured(wide.x != wide.y ? Mixed(at, each, vec2(wide.y, wide.x)) : wide.x ? Wide(at, each) : Exact(at), at);
}
// The planes are finer than the image that is drawn on, which has 8 bits a colour. Rounded, a dark sky would become stripes; with half a step of noise before that the mean of
// some pixels, and of some pictures, is the colour itself. The pattern (Jorge Jimenez, "interleaved gradient noise") has all values in each few pixels beside each other.
vec3 Noise() {
	vec2 at = gl_FragCoord.xy + 5.588238 * noise;
	return fract(52.9829189 * fract(vec3(dot(at, vec2(0.06711056, 0.00583715)), dot(at + 47.0, vec2(0.06711056, 0.00583715)), dot(at + 101.0, vec2(0.06711056, 0.00583715))))) - 0.5;
}
// A title's SDR picture goes to its screen as it is, and such screens have gamma 2.2: read as sRGB its dark parts are too bright. The PS VR2's panel has the colours of P3 (D65) besides, and
// a title's eyes are made for that: taken for BT.709's they are too pale. Here is its light, 0 to 1, in the colours that it has.
vec3 ScreenLight(vec3 c) {
	return pow(clamp(c, 0.0, 1.0), vec3(2.2));
}
// sRGB's numbers, which the image that is drawn on keeps.
vec3 Numbers(vec3 light) {
	return mix(light * 12.92, 1.055 * pow(light, vec3(1.0 / 2.4)) - 0.055, greaterThan(light, vec3(0.0031308)));
}
// In BT.709. A colour that only P3 has ends at its edge.
vec3 ScreenOnSdr(vec3 c) {
	const mat3 TO_709 = mat3(1.224940, -0.042057, -0.019638, -0.224940, 1.042057, -0.078636, 0.0, 0.0, 1.098274);
	vec3 light = ScreenLight(c);
	return Numbers((hdr & 8) != 0 ? clamp(TO_709 * light, 0.0, 1.0) : light);
}
// In PQ, whose BT.2020 has all of them.
vec3 ScreenOnHdr(vec3 c, float white_nits) {
	const mat3 FROM_P3  = mat3(0.753833, 0.045744, -0.001210, 0.198597, 0.941777, 0.017602, 0.047570, 0.012479, 0.983609);
	const mat3 FROM_709 = mat3(0.627404, 0.069097, 0.016391, 0.329283, 0.919540, 0.088013, 0.043313, 0.011362, 0.895595);
	return PqOf(((hdr & 8) != 0 ? FROM_P3 : FROM_709) * ScreenLight(c) * (white_nits / 10000.0));
}
void main() {
	vec3 sum = way == SHARP ? Sharp() : way == PLAIN ? Plain() : Coloured(Bright(gl_FragCoord.xy), gl_FragCoord.xy);
	if ((hdr & 2) != 0) { // it keeps PQ's numbers as they are written, in 10 bits or finer
		vec3 pq = (hdr & 1) != 0 ? sum : (hdr & 4) != 0 ? ScreenOnHdr(sum, nits) : SdrOnHdr(sum, nits);
		if (noise > 0.0) pq += Noise() / 1023.0;
		result = vec4(clamp(pq, 0.0, 1.0), 1.0);
		return;
	}
	if ((hdr & 1) != 0) sum = Numbers(pow(HdrOnSdr(clamp(sum, 0.0, 1.0), nits), vec3(2.2))); // (the same numbers as the window has for its screen, and the same light)
	else if (curve != 1.0) sum = pow(clamp(sum, 0.0, 1.0), vec3(curve));
	if ((hdr & 4) != 0) sum = ScreenOnSdr(sum);
	if (noise > 0.0) sum += Noise() / 255.0;
	sum    = clamp(sum, 0.0, 1.0);
	result = vec4(mix(sum / 12.92, pow((sum + 0.055) / 1.055, vec3(2.4)), greaterThan(sum, vec3(0.04045))), 1.0);
}
