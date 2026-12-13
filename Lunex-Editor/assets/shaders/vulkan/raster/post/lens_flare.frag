// Fragment:
// Lens flare: ghosts, halo and anamorphic streak of the bloom image (screen space)
// A: ghosts, halo radius, distortion, streaks. B.x aspect, B.yz = source texel

#include "common.glsl"

vec3 Fetch(vec2 uv, vec2 dir, float amount) {
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return vec3(0.0);
	return min(vec3(texture(tSrc, uv + dir * amount).r, texture(tSrc, uv).g, texture(tSrc, uv - dir * amount).b), vec3(6.0));
}
void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	vec2 flip = 1.0 - uv;
	vec2 toCenter = vec2(0.5) - flip;
	vec2 dir = length(toCenter) > 1e-4 ? normalize(toCenter) : vec2(0.0);
	float amount = 0.006 * PP.A.z;
	vec3 sum = vec3(0.0);
	int ghosts = int(PP.A.x);
	const vec3 tint[4] = vec3[](vec3(1.0, 0.75, 0.5), vec3(0.6, 0.85, 1.0), vec3(0.8, 1.0, 0.7), vec3(1.0, 0.7, 0.95));
	for (int i = 0; i < ghosts; i++) {
		vec2 g = flip + toCenter * (0.35 * float(i) + (i > 1 ? 0.2 : 0.0));
		float w = pow(clamp(1.0 - length(g - 0.5) / 0.7, 0.0, 1.0), 3.0);
		sum += Fetch(g, dir, amount) * w * tint[i & 3] * 0.12;
	}
	// Halo ring around the image center
	vec2 hd = vec2(toCenter.x * PP.B.x, toCenter.y);
	hd = length(hd) > 1e-4 ? normalize(hd) : vec2(0.0);
	vec2 h = flip + vec2(hd.x / PP.B.x, hd.y) * PP.A.y;
	sum += Fetch(h, dir, amount * 1.5) * pow(clamp(1.0 - length(h - 0.5) / 0.6, 0.0, 1.0), 3.0) * 0.15;
	// Anamorphic streak
	if (PP.A.w > 0.0) {
		vec3 streak = vec3(0.0);
		float total = 0.0;
		for (int i = -20; i <= 20; i++) {
			float x = float(i) / 20.0;
			float w = exp(-abs(x) * 3.0);
			streak += texture(tSrc, uv + vec2(x * abs(x) * 0.35, 0.0)).rgb * w;
			total += w;
		}
		sum += streak / total * vec3(0.55, 0.7, 1.0) * PP.A.w * 1.6;
	}
	oColor = vec4(min(sum, vec3(64.0)), 1.0);
}
