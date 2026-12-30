#version 450
// A part of a controller, as one eye sees it.
layout(push_constant) uniform Push {
	vec4 rows[3]; // from the part's own place to the eye's, which looks along -z
	vec4 view;    // what of all that the eye sees is drawn: for x its scale and shift, and for y
	vec4 colour;
	vec4 up;      // for the eye; w: what is clearer than this is not there
};
layout(location = 0) in vec3 at;
layout(location = 1) in vec4 normal;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec3 eye_at;
layout(location = 1) out vec3 eye_normal;
layout(location = 2) out vec2 eye_uv;
const float NEAR = 0.05; // metres
void main() {
	eye_at      = vec3(dot(rows[0], vec4(at, 1.0)), dot(rows[1], vec4(at, 1.0)), dot(rows[2], vec4(at, 1.0)));
	eye_normal  = vec3(dot(rows[0].xyz, normal.xyz), dot(rows[1].xyz, normal.xyz), dot(rows[2].xyz, normal.xyz));
	eye_uv      = uv;
	gl_Position = vec4(view.x * eye_at.x + view.y * eye_at.z, view.z * eye_at.y + view.w * eye_at.z, -eye_at.z - NEAR, -eye_at.z);
}
