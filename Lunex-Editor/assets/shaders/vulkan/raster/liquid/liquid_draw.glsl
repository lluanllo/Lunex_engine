// What the passes that draw a liquid share
#include "liquid_common.glsl"
layout(set = 1, binding = 10) uniform sampler2D tDepth;      // of the scene without it
layout(set = 1, binding = 21) uniform sampler2D tDistance;   // to its surface, 0 where there is none
layout(set = 1, binding = 22) uniform sampler2D tThickness;  // meters, and those of foam
layout(push_constant) uniform Params { ivec4 A; ivec4 B; } PP;   // A: 1 = depth holds GL z, size of the image, what the pass says
float DepthOf(float distance_) {
	vec4 c = F.Proj * vec4(0.0, 0.0, -distance_, 1.0);
	float z = c.z / c.w;
	return PP.A.x != 0 ? z * 0.5 + 0.5 : z;
}
// Where a pixel is in the view, at a distance along its axis
vec3 ViewAt(vec2 uv, float distance_) {
	vec2 ndc = uv * 2.0 - 1.0 - F.Jitter.xy;
	if (F.Proj[3][3] == 0.0) return vec3((ndc + F.Proj[2].xy) / vec2(F.Proj[0][0], F.Proj[1][1]) * distance_, -distance_);
	return vec3((ndc - F.Proj[3].xy) / vec2(F.Proj[0][0], F.Proj[1][1]), -distance_);
}
// Pixels a meter takes at a distance
float PixelsAt(float distance_) { return F.Proj[1][1] * 0.5 * float(PP.A.z) / (F.Proj[3][3] == 0.0 ? max(distance_, 1e-3) : 1.0); }
