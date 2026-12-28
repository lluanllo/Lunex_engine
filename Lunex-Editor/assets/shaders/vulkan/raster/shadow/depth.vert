// Vertex:
// Depth-only pass from the sun (also the selection mask with MASK)
// Compiled with: SKINNED (bones), MASK (selection mask), LOCAL (spot and point light tiles)

#include "../lib/common.glsl"

layout(location = 0) in vec3 aPos;
#ifndef SKINNED
#include "../../../shared/nature_wind.glsl"
layout(location = 9) in vec4 aColor;
#endif
#include "../lib/skin.glsl"
void main() {
#ifdef MASK
	// (the outline mask draws one object at a time, like the other editor overlays)
	mat4 model = P.Model;
	int boneOffset = P.BoneOffset, wind = P.PrevBones;
#else
	Instance inst = Inst[DrawIds[gl_InstanceIndex]];
	mat4 model = inst.Model;
	int boneOffset = inst.Ids.y, wind = inst.Ids.w;
#endif
#ifdef SKINNED
	mat4 skin = SkinMatrix(boneOffset);
	if (SkinWeightTotal() > 0.0) model = model * skin;
#endif
	vec4 world = model * vec4(aPos, 1.0);
#ifndef SKINNED
	// (it does not tremble in its shadow: that takes its normal)
	if (wind >= 0) world.xyz += PlantWind(B[wind][0], world.xyz, model[3].xyz, length(model[1].xyz), aColor);
#endif
#ifdef MASK
	gl_Position = F.ViewProj * world;
#elif defined(LOCAL)
	gl_Position = LS[P.Material].VP * world;   // Material = local shadow tile
#else
	gl_Position = F.SunCascades[P.Material] * world;   // Material = cascade
#endif
}
