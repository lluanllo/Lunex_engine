// Vertex:
// Depth-only pass from the sun (also the selection mask with MASK)
// Compiled with: SKINNED (bones), MASK (selection mask), LOCAL (spot and point light tiles)

#include "../lib/common.glsl"

layout(location = 0) in vec3 aPos;
#ifdef SKINNED
layout(location = 6) in ivec4 aBones;
layout(location = 7) in vec4 aWeights;
#endif
void main() {
	mat4 model = P.Model;
#ifdef SKINNED
	mat4 skin = aWeights.x * B[P.BoneOffset + aBones.x] + aWeights.y * B[P.BoneOffset + aBones.y] +
	            aWeights.z * B[P.BoneOffset + aBones.z] + aWeights.w * B[P.BoneOffset + aBones.w];
	if (aWeights.x + aWeights.y + aWeights.z + aWeights.w > 0.0) model = model * skin;
#endif
#ifdef MASK
	gl_Position = F.ViewProj * (model * vec4(aPos, 1.0));
#elif defined(LOCAL)
	gl_Position = LS[P.Material].VP * (model * vec4(aPos, 1.0));   // Material = local shadow tile
#else
	gl_Position = F.SunCascades[P.Material] * (model * vec4(aPos, 1.0));   // Material = cascade
#endif
}
