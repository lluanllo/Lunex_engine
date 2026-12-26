// The triangles as they were drawn: a color for each cluster of the large meshes, and for the others one for their
// level of detail (P.Material: 0 the whole mesh, then 1, 2...)

#include "../lib/common.glsl"
#ifdef GROUPS
layout(location = 0) flat in uint vGroup;
#endif

layout(location = 0) out vec4 oColor;
uint Mix(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
void main() {
#ifdef GROUPS
	const uint h = Mix(vGroup + 1u);
	vec3 c = 0.25 + 0.75 * vec3(h & 255u, h >> 8 & 255u, h >> 16 & 255u) / 255.0;
#else
	const vec3 levels[5] = vec3[5](vec3(0.8), vec3(0.45, 0.75, 0.4), vec3(0.85, 0.8, 0.3), vec3(0.9, 0.55, 0.25), vec3(0.85, 0.3, 0.3));
	vec3 c = levels[clamp(P.Material, 0, 4)];
#endif
	c *= 0.78 + 0.22 * float(Mix(uint(gl_PrimitiveID)) & 255u) / 255.0;   // (its triangles)
	oColor = vec4(c, 0.88);
}
