#version 450
// The surface of a controller, in a light that fits the pages: soft from above, a lamp behind the player, and a little of the pages' blue along the edges, so that a black one is seen on black.
layout(constant_id = 0) const bool CUT = false; // it has holes
layout(set = 0, binding = 0) uniform sampler2D picture;
layout(push_constant) uniform Push {
	vec4 rows[3];
	vec4 view;
	vec4 colour;
	vec4 up;
};
layout(location = 0) in vec3 eye_at;
layout(location = 1) in vec3 eye_normal;
layout(location = 2) in vec2 eye_uv;
layout(location = 0) out vec4 result;
const vec3 EDGE = vec3(0.19, 0.40, 1.0); // ui/look.h: ACCENT, as light
void main() {
	vec4 own = texture(picture, eye_uv) * colour;
	if (CUT && own.a < up.w) discard;
	vec3  to_eye = normalize(-eye_at);
	vec3  normal = normalize(eye_normal);
	normal       = gl_FrontFacing ? normal : -normal;
	vec3  lamp   = normalize(up.xyz + 1.5 * to_eye);
	float light  = 0.20 + 0.25 * (0.5 + 0.5 * dot(normal, up.xyz)) + 0.65 * max(dot(normal, lamp), 0.0);
	float shine  = 0.05 * pow(max(dot(normal, normalize(lamp + to_eye)), 0.0), 24.0);
	float edge   = 0.16 * pow(1.0 - clamp(dot(normal, to_eye), 0.0, 1.0), 3.0);
	result       = vec4(min(own.rgb * light + shine + EDGE * edge, vec3(1.0)), 1.0); // (in images of half floats, too: no brighter than the pages)
}
