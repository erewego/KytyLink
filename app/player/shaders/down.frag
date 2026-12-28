#version 450
#extension GL_GOOGLE_include_directive : require
#include "shown.glsl"
// The second step: what source.frag has scaled across is scaled down the screen, and is numbers of the screen again.
layout(set = 0, binding = 3) uniform sampler2D across;
layout(std430, set = 0, binding = 4) readonly buffer Filter { float data[]; };
layout(push_constant) uniform Push { // as in source.frag, but for the last
	vec4  colour;
	vec2  chroma_most;
	ivec2 offset;
	ivec2 last;
	int   taps;
	int   from;
	int   light;
	float white_nits;
	int   convert;
};
layout(location = 0) out vec4 result;
void main() {
	ivec2 at    = ivec2(gl_FragCoord.xy) - offset;
	int   k     = from + at.y * (taps + 1), first = int(data[k]);
	vec4  sum   = vec4(0.0);
	for (int i = 0; i < taps; i++) {
		float share = data[k + 1 + i];
		if (share != 0.0) sum += share * texelFetch(across, ivec2(at.x, clamp(first + i, 0, last.y)), 0);
	}
	sum = clamp(sum, 0.0, 1.0);
	// (no colour is more than its alpha: it is multiplied by it, and the filter swings over a little at edges)
	result = Shown(vec4(light != 0 ? sqrt(sum.rgb) : min(sum.rgb, vec3(sum.a)), sum.a), convert, white_nits);
}
