#version 450
// The ray from a hand to the pages: from the lower edge up, soft at its sides and weaker with the way. It begins at once, at the tip of what is held.
layout(push_constant) uniform Push {
	vec2 size;
};
layout(location = 0) out vec4 result;
void main() {
	vec2 at = gl_FragCoord.xy / size;
	result  = vec4(0.7 * smoothstep(0.0, 1.0, 1.0 - abs(2.0 * at.x - 1.0)) * mix(0.25, 1.0, at.y));
}
