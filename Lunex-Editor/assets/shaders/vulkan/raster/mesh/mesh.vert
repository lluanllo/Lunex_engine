// Vertex: meshes of the scene
// Compiled with: SKINNED (bones), SUN or LOCAL (into a shadow map: casters with holes, that look at their material)

#include "../lib/common.glsl"
#include "../../shared/vertex.glsl"
#include "../../../shared/nature_wind.glsl"

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
layout(location = 3) in uint aTangent;         // packed (GpuVertex)
layout(location = 4) in uint aBitangent;
layout(location = 8) in vec2 aUV1;         // second UV set
layout(location = 9) in vec4 aColor;       // vertex color
#include "../lib/skin.glsl"
layout(location = 0) out vec3 vPos;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec2 vUV;
layout(location = 3) out vec3 vTangent;
layout(location = 4) out vec3 vBitangent;
layout(location = 5) out vec4 vClip;       // this frame and the last one: motion vectors
layout(location = 6) out vec4 vPrevClip;
layout(location = 7) out vec2 vUV1;
layout(location = 8) out vec4 vColor;
layout(location = 9) flat out int vInstance;
void main() {
	vInstance = int(DrawIds[gl_InstanceIndex]);
	Instance inst = Inst[vInstance];
	mat4 model = inst.Model;
	mat4 prevModel = inst.Ids.z >= 0 ? B[inst.Ids.z] : inst.Model;
#ifdef SKINNED
	mat4 skin = SkinMatrix(inst.Ids.y);
	if (SkinWeightTotal() > 0.0) {
		mat4 prevSkin = inst.Ids.w >= 0 ? SkinMatrix(inst.Ids.w) : skin;   // last frame's pose: the motion of the animation itself
		model = model * skin;
		prevModel = prevModel * prevSkin;
	}
#endif
	vec4 world = model * vec4(aPos, 1.0), before = prevModel * vec4(aPos, 1.0);
	mat3 nm = transpose(inverse(mat3(model)));
	vNormal = normalize(nm * aNormal);
#ifndef SKINNED
	if (inst.Ids.w >= 0) {   // a plant: what the wind does to it
		float scale = length(model[1].xyz);
		before.xyz += PlantWind(B[inst.Ids.w][1], before.xyz, prevModel[3].xyz, scale, aColor);
		world.xyz += PlantWind(B[inst.Ids.w][0], world.xyz, model[3].xyz, scale, aColor);
	}
#endif
	vTangent = normalize(nm * UnpackTangent(aTangent));
	vBitangent = normalize(nm * UnpackTangent(aBitangent));
	vPos = world.xyz;
	vUV = aUV;
	vUV1 = aUV1;
	vColor = aColor;
	vClip = F.ViewProj * world;
	vPrevClip = F.PrevViewProj * before;
#if defined(SUN)
	gl_Position = F.SunCascades[P.Material] * world;   // Material = cascade
#elif defined(LOCAL)
	gl_Position = LS[P.Material].VP * world;           // Material = local shadow tile
#else
	gl_Position = vClip + vec4(F.Jitter.xy * vClip.w, 0.0, 0.0);   // motion vectors stay without it
#endif
}
