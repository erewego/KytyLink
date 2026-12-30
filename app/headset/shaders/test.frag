#version 450
// The picture test (--picture-test), in light, on an image that is finer and goes higher than a screen's numbers. Above: 1, 1.5, 2 and 4 times the brightest of a picture: alike,
// and what is beyond 1 is cut off. Below: a dark ramp, over it in steps of 8 bits, under it of 10: stripes in the upper one alone, and more than 8 bits arrive.
layout(push_constant) uniform Push {
	vec2 size;
};
layout(location = 0) out vec4 result;
float Light(float c) {
	return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}
void main() {
	vec2  at    = gl_FragCoord.xy / size;
	float field = floor(at.x * 4.0), inside = fract(at.x * 4.0);
	if (at.y < 0.5) {
		bool shown = inside > 0.06 && inside < 0.94 && at.y > 0.04 && at.y < 0.46;
		result     = vec4(vec3(shown ? (field == 0.0 ? 1.0 : field == 1.0 ? 1.5 : field == 2.0 ? 2.0 : 4.0) : 0.0), 1.0);
		return;
	}
	float steps = at.y < 0.75 ? 255.0 : 1023.0;
	result      = vec4(vec3(Light(floor(mix(0.03, 0.11, at.x) * steps + 0.5) / steps)), 1.0);
}
