// The last step of each layer: from the numbers that it is made of to those of the screen. A layer lies over what is there, and its colours are multiplied by
// their alpha: that is taken away before a number becomes another one, and put back.
const int AS_IT_IS = 0, SDR_ON_HDR = 1, HDR_ON_SDR = 2; // Layer::Convert

vec3 PqOf(vec3 light) { // ST 2084; 1 is 10,000 nits
	vec3 p = pow(clamp(light, 0.0, 1.0), vec3(0.1593017578125));
	return pow((0.8359375 + 18.8515625 * p) / (1.0 + 18.6875 * p), vec3(78.84375));
}
vec3 LightOf(vec3 pq) {
	vec3 p = pow(clamp(pq, 0.0, 1.0), vec3(1.0 / 78.84375));
	return pow(max(p - 0.8359375, 0.0) / (18.8515625 - 18.6875 * p), vec3(1.0 / 0.1593017578125));
}
// As the system lays SDR windows on a screen in HDR: sRGB's curve, BT.709's colours, and white as bright as the system has it.
vec3 SdrOnHdr(vec3 c, float white_nits) {
	c = clamp(c, 0.0, 1.0);
	vec3 light = mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), greaterThan(c, vec3(0.04045)));
	const mat3 TO_2020 = mat3(0.627404, 0.069097, 0.016391, 0.329283, 0.919540, 0.088013, 0.043313, 0.011362, 0.895595);
	return PqOf(TO_2020 * light * (white_nits / 10000.0));
}
// For a screen that is not in HDR (any more): white is so many nits, 203 (ITU-R BT.2408) unless the player wants another, and the curve gamma 2.2, as Kyty does it for such a screen. From three quarters
// of white on brightness rolls off, so that 10,000 nits are just white.
const float USUAL_WHITE = 203.0;
vec3 HdrOnSdr(vec3 pq, float white_nits) {
	const mat3 TO_709 = mat3(1.660491, -0.124550, -0.018151, -0.587641, 1.132900, -0.100579, -0.072850, -0.008349, 1.118730);
	const float KNEE = 0.75, SPAN = 1.0 - KNEE;
	float most  = (10000.0 / white_nits - KNEE) / SPAN;
	vec3  light = max(TO_709 * LightOf(pq) * (10000.0 / white_nits), 0.0);
	float all   = dot(light, vec3(0.2126, 0.7152, 0.0722));
	if (all > KNEE) {
		float x = (all - KNEE) / SPAN;
		light *= (KNEE + SPAN * x * (1.0 + x / (most * most)) / (1.0 + x)) / all;
	}
	return pow(clamp(light, 0.0, 1.0), vec3(1.0 / 2.2));
}
vec4 Shown(vec4 c, int convert, float white_nits) {
	if (convert == AS_IT_IS || c.a <= 0.0) return c;
	vec3 own = c.rgb / c.a;
	return vec4((convert == SDR_ON_HDR ? SdrOnHdr(own, white_nits) : HdrOnSdr(own, USUAL_WHITE)) * c.a, c.a);
}
