// Vertex:
// Depth-only pass from the sun (also the selection mask with MASK)
// Compiled with: SKINNED (bones), MASK (selection mask), LOCAL (spot and point light tiles)

#include "../lib/common.glsl"

layout(location = 0) in vec3 aPos;
#include "../lib/skin.glsl"
void main() {
	mat4 model = P.Model;
#ifdef SKINNED
	mat4 skin = SkinMatrix(P.BoneOffset);
	if (SkinWeightTotal() > 0.0) model = model * skin;
#endif
#ifdef MASK
	gl_Position = F.ViewProj * (model * vec4(aPos, 1.0));
#elif defined(LOCAL)
	gl_Position = LS[P.Material].VP * (model * vec4(aPos, 1.0));   // Material = local shadow tile
#else
	gl_Position = F.SunCascades[P.Material] * (model * vec4(aPos, 1.0));   // Material = cascade
#endif
}
