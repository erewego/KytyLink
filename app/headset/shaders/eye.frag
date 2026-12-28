#version 450
// One eye of the title's picture, or its flat one, from the planes that the decoder made. A title that draws foveated squeezes the edges of its eyes; the
// tables say for each column and row of the even picture where it lies in the eye. Four looks at each pixel: where the title drew finest, more than one of
// its pixels falls on one here. What is drawn on takes light and keeps it as the screen's numbers itself.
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
	int   looks;   // 1: pixel for pixel
};
layout(location = 0) out vec4 result;
float Look(int from, int count, float s) {
	float at = clamp(s * float(count) - 0.5, 0.0, float(count - 1));
	int   k  = min(int(at), count - 2);
	return mix(place[from + k], place[from + k + 1], at - float(k));
}
vec3 Sample(vec2 s) {
	if (columns > 1 && rows > 1) s = vec2(Look(first, columns, s.x), Look(first + columns, rows, s.y));
	// (Colour has half the pixels: a whole one from the edge, so that the other eye does not shine in.)
	vec2  at   = vec2(left, 0.0) + clamp(s * part, vec2(0.5), part - 0.5);
	vec2  half_at = vec2(left, 0.0) + clamp(s * part, vec2(1.0), part - 1.0);
	float y = textureLod(plane_y, at / coded, 0.0).x, cb = textureLod(plane_cb, half_at / coded, 0.0).x - 0.5, cr = textureLod(plane_cr, half_at / coded, 0.0).x - 0.5;
	return vec3(y + colour.x * cr, y - colour.y * cb - colour.z * cr, y + colour.w * cb);
}
void main() {
	vec3 sum = vec3(0.0);
	if (looks == 1) {
		sum = Sample(gl_FragCoord.xy / made);
	} else {
		for (int i = 0; i < 4; i++) sum += 0.25 * Sample((gl_FragCoord.xy - 0.25 + 0.5 * vec2(i & 1, i >> 1)) / made);
	}
	sum    = clamp(sum, 0.0, 1.0);
	result = vec4(mix(sum / 12.92, pow((sum + 0.055) / 1.055, vec3(2.4)), greaterThan(sum, vec3(0.04045))), 1.0);
}
