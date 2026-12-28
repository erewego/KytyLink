#version 450
// A picture with alpha that hangs in the room: the menu, or the pages. Its colours are the screen's, already multiplied by alpha.
// They were made to be mixed as on a screen, by the screen's numbers, and a headset's runtime mixes light. Over black that takes another alpha, or shadows and
// clear panels would let through several times what they do on a screen. The colours themselves come out as they are.
layout(set = 0, binding = 0) uniform sampler2D picture;
layout(push_constant) uniform Push {
	ivec2 last; // its last pixel
	int   step; // so many of its pixels each way for one here
};
layout(location = 0) out vec4 result;
vec4 Light(vec4 c) {
	return mix(c / 12.92, pow((c + 0.055) / 1.055, vec4(2.4)), greaterThan(c, vec4(0.04045)));
}
void main() {
	ivec2 from = ivec2(gl_FragCoord.xy) * step, to = min(from + step - 1, last);
	vec4  sum  = vec4(0.0);
	for (int y = from.y; y <= to.y; y++) for (int x = from.x; x <= to.x; x++) sum += texelFetch(picture, ivec2(x, y), 0);
	sum    = clamp(sum / float((to.x - from.x + 1) * (to.y - from.y + 1)), 0.0, 1.0);
	result = vec4(Light(sum).rgb, 1.0 - Light(vec4(1.0 - sum.a)).a);
}
