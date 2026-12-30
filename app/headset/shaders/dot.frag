#version 450
// The dot where the ray meets the pages: white with a thin dark edge, so that it is seen on every colour, and soft at its rim. A pixel is left free around it. (As app/window/windowPointer.cpp has it.)
layout(push_constant) uniform Push {
	vec2 size;
};
layout(location = 0) out vec4 result;
const float WHITE = 0.81; // of its radius
void main() {
	float at     = length(gl_FragCoord.xy - 0.5 * size);
	float radius = 0.5 * size.x - 1.0;
	result       = vec4(vec3(clamp(WHITE * radius - at + 0.5, 0.0, 1.0)), clamp(radius - at + 0.5, 0.0, 1.0));
}
