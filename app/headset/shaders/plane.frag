#version 450
// A picture with alpha that hangs in the room: the menu, or the pages. Its colours are the screen's, already multiplied by alpha.
// They were made to be mixed as on a screen, by the screen's numbers, and a headset's runtime mixes light. Over black that takes another alpha, or shadows and
// clear panels would let through several times what they do on a screen. The colours themselves come out as they are.
layout(set = 0, binding = 0) uniform sampler2D picture;
layout(push_constant) uniform Push {
	ivec2 last;  // its last pixel
	vec2  ratio; // so many of its pixels for one here, each way; 1: they are taken as they are
};
layout(location = 0) out vec4 result;
vec4 Light(vec4 c) {
	return mix(c / 12.92, pow((c + 0.055) / 1.055, vec4(2.4)), greaterThan(c, vec4(0.04045)));
}
void main() {
	vec2  from = floor(gl_FragCoord.xy) * ratio, to = min(from + ratio, vec2(last + 1)); // each pixel counts for as much of it as falls in there
	ivec2 first = ivec2(from), end = min(ivec2(ceil(to)) - 1, last);
	vec4  sum = vec4(0.0);
	float all = 0.0;
	for (int y = first.y; y <= end.y; y++) for (int x = first.x; x <= end.x; x++) {
		vec2  part  = max(min(vec2(x, y) + 1.0, to) - max(vec2(x, y), from), 0.0);
		float share = part.x * part.y;
		sum += texelFetch(picture, ivec2(x, y), 0) * share;
		all += share;
	}
	sum    = clamp(sum / all, 0.0, 1.0);
	result = vec4(Light(sum).rgb, 1.0 - Light(vec4(1.0 - sum.a)).a);
}
