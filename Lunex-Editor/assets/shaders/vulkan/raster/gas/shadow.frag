// Fragment:
// How much of the sun's light the smoke of a domain stops along the ray of the pixel, times 1, its depth and its square
// (Volumes/SmokeShadowMap). tA = medium

#include "../lib/frame.glsl"
#define GAS_BRICKS readonly
#include "gas_common.glsl"

layout(location = 0) in vec3 vWorld;
layout(location = 0) out vec4 oSums;

void main() {
	// From where the light leaves the box back to where it comes in, in cells
	vec3 o = (D.ToGrid * vec4(vWorld, 1.0)).xyz, r = D.Sun.xyz / D.Step.y;
	vec3 inv = 1.0 / (mix(vec3(-1.0), vec3(1.0), greaterThanEqual(r, vec3(0.0))) * max(abs(r), vec3(1e-6)));
	vec3 far = max(-o * inv, (vec3(D.Size.xyz) - o) * inv);
	float end = min(far.x, min(far.y, far.z)), leaves = (F.SmokeMap * vec4(vWorld, 1.0)).z;
	int steps = clamp(int(end / D.Step.y), 4, 40);
	float dt = end / float(steps);
	vec3 sum = vec3(0.0), n = 1.0 / vec3(D.Size.xyz);
	for (int i = 0; i < steps; i++) {
		float t = (float(i) + 0.5) * dt;
		vec3 g = o + r * t;
		if (BrickAge(BrickOf(clamp(ivec3(g * 2.0) / kBrick, ivec3(0), BrickGrid() - 1))) == 0u) continue;
		vec4 q = texture(tA, g * n);
		float stops = q.z * Fade(g) * D.Smoke.w * dt, z = leaves - t;
		sum += stops * vec3(1.0, z, z * z);
	}
	if (sum.x < 1e-4) discard;
	oSums = vec4(sum, 1.0);
}
