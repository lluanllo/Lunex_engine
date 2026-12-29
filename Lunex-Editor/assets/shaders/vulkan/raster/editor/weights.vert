// Vertex:
// Weight paint view: the mesh drawn with the weight of one bone (P.Material & 0xFFFF)
// Compiled with: SKINNED (the weights come from the bones) or nothing (a mesh without skeleton: one value per vertex)

#include "../lib/common.glsl"

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
#include "../lib/skin.glsl"
#ifndef SKINNED
layout(location = 6) in float aWeight;   // of the group shown (CompositePass)
#endif
layout(location = 0) out float vWeight;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec3 vPos;
void main() {
	mat4 model = P.Model;
#ifdef SKINNED
	if (SkinWeightTotal() > 0.0) model = model * SkinMatrix(P.BoneOffset);
	vWeight = SkinWeightOf(P.Material & 0xFFFF);
#else
	vWeight = aWeight;
#endif
	vec4 world = model * vec4(aPos, 1.0);
	vNormal = normalize(transpose(inverse(mat3(model))) * aNormal);
	vPos = world.xyz;
	gl_Position = F.ViewProj * world;
}
