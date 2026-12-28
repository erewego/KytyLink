#version 450
#extension GL_GOOGLE_include_directive : require
#include "shown.glsl"
// Reads the picture as it came: the planes that the decoder made (brightness, and colour at half the size, its places in the middle of each four pixels, or at the same size), or
// colours with alpha. Pixel for pixel, or, as the first of two steps, scaled across: `width` pixels of the screen wide, and as high as the picture is.
layout(constant_id = 0) const bool PLANES = true;
layout(set = 0, binding = 0) uniform sampler2D plane_y; // or the colours with alpha
layout(set = 0, binding = 1) uniform sampler2D plane_cb;
layout(set = 0, binding = 2) uniform sampler2D plane_cr;
layout(std430, set = 0, binding = 4) readonly buffer Filter { float data[]; }; // for each pixel: the first one it takes, then `taps` shares
layout(push_constant) uniform Push {
	vec4  colour;      // red from cr, green from cb and cr, blue from cb
	vec2  chroma_most; // in the planes of colour: beyond it nothing belongs to the picture
	ivec2 offset;      // of the picture on the screen
	ivec2 last;        // its last pixel
	int   taps;        // 0: pixel for pixel
	int   from;        // in `data`
	int   light;       // not 0: hand on light (about the square) and not the picture's numbers
	float white_nits;  // of SDR on an HDR screen
	int   convert;     // shown.glsl, in the last step
	float chroma;      // so many pixels of colour, each way, to one of brightness: a half, or 1
};
layout(location = 0) out vec4 result;
vec4 Read(ivec2 at) {
	at = clamp(at, ivec2(0), last);
	if (!PLANES) return texelFetch(plane_y, at, 0);
	vec2  in_colour = min((vec2(at) + 0.5) * chroma, chroma_most) / vec2(textureSize(plane_cb, 0));
	float y = texelFetch(plane_y, at, 0).x, cb = textureLod(plane_cb, in_colour, 0.0).x - 0.5, cr = textureLod(plane_cr, in_colour, 0.0).x - 0.5;
	vec3  rgb = clamp(vec3(y + colour.x * cr, y - colour.y * cb - colour.z * cr, y + colour.w * cb), 0.0, 1.0);
	return vec4(light != 0 ? rgb * rgb : rgb, 1.0);
}
void main() {
	ivec2 at = ivec2(gl_FragCoord.xy) - offset;
	if (taps == 0) {
		result = Shown(Read(at), convert, white_nits);
		return;
	}
	int  k   = from + at.x * (taps + 1), first = int(data[k]);
	vec4 sum = vec4(0.0);
	for (int i = 0; i < taps; i++) {
		float share = data[k + 1 + i];
		if (share != 0.0) sum += share * Read(ivec2(first + i, at.y));
	}
	result = sum;
}
