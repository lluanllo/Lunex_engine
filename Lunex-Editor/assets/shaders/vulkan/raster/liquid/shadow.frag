// Fragment: the sun's light that a drop stops, or (SOLIDS) the shapes of the graph that stand in the box, times 1, its
// depth and its square (Volumes/SmokeShadowMap)
#include "../lib/frame.glsl"
#define LIQUID_DROPS readonly
#include "liquid_draw.glsl"
layout(location = 0) out vec4 oSums;
#ifdef SOLIDS
#include "../gas/gas_shapes.glsl"
layout(location = 0) in vec3 vWorld;
void main() {
	vec3 o = (D.ToGrid * vec4(vWorld, 1.0)).xyz, r = D.Sun.xyz / D.Step.y, none;
	vec3 inv = 1.0 / (mix(vec3(-1.0), vec3(1.0), greaterThanEqual(r, vec3(0.0))) * max(abs(r), vec3(1e-6)));
	vec3 far_ = max(-o * inv, (vec3(D.Size.xyz) - o) * inv);
	float end = min(far_.x, min(far_.y, far_.z)), leaves = (F.SmokeMap * vec4(vWorld, 1.0)).z, t = 0.0;
	// (from the ground up: the first surface it meets is the one that is nearest to what is in its shadow)
	for (int i = 0; i < 64 && t < end; i++) {
		float d = ShapesAt(int(D.Solids[0].Middle.x), int(D.Solids[0].Middle.y), o + r * t, none);
		if (d < D.Step.y * 0.1) { float z = leaves - t - D.Step.y, much = 8.0 * D.Liquid[5].w; oSums = vec4(much * vec3(1.0, z, z * z), 1.0); return; }
		t += max(d * 0.7, D.Step.y * 0.3);
	}
	discard;
}
#else
layout(location = 0) in vec2 vAt;
layout(location = 1) in vec3 vMiddle;   // z its depth in the map
layout(location = 2) in vec2 vDrop;
void main() {
	float k = dot(vAt, vAt);
	if (k > 1.0) discard;
	// (most of the light goes through it, but not straight)
	float stops = 0.6 * sqrt(1.0 - k) * vDrop.x * (1.6 + D.Liquid[2].w + 8.0 * vDrop.y), z = vMiddle.z;
	oSums = vec4(stops * vec3(1.0, z, z * z), 1.0);
}
#endif
