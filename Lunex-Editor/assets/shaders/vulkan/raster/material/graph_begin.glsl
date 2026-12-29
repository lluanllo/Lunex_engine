// Start of a material made with nodes. The renderer appends the code generated from the graph
// and then graph_end.glsl (see VulkanSceneRenderer: graph pipelines).
// Node graph material: generated code (MaterialGraphCompiler) between header and main

#include "../lib/common.glsl"
#include "../lib/shading.glsl"
#include "../lib/mesh_outputs.glsl"

#define LNX_UV vUV
#define LNX_UV1 vUV1
#define LNX_COLOR vColor
#define LNX_POS vPos
#ifdef DECAL
#define LNX_TEXTURE(s, uv) DecalTexture(s, uv)
#define LNX_NORMAL vNormal
#define LNX_MODEL D[vDecal].World
#define LNX_MODEL_INV D[vDecal].Inverse
#define LNX_OBJECT_ID float(D[vDecal].Ids.x)
// (its picture is in X and Y, as on a wall: what is made from the position, bricks or stripes, is seen as it is)
#define LNX_OBJPOS vec3(LNX_UV - 0.5, (LNX_MODEL_INV * vec4(LNX_POS, 1.0)).y)
#else
#ifdef VOXEL
#define LNX_TEXTURE(s, uv) VoxelTexture(s, uv)
#define LNX_NORMAL vNormal
#else
#define LNX_TEXTURE(s, uv) texture(s, uv, F.Jitter.z)
#define LNX_NORMAL ((gl_FrontFacing ? 1.0 : -1.0) * normalize(vNormal))
#endif
#define LNX_MODEL Inst[vInstance].Model
#define LNX_MODEL_INV inverse(Inst[vInstance].Model)
#define LNX_OBJECT_ID float(Inst[vInstance].Ids.x)
#define LNX_OBJPOS (LNX_MODEL_INV * vec4(LNX_POS, 1.0)).xyz
#endif
#define LNX_TBN mat3(normalize(vTangent), normalize(vBitangent), LNX_NORMAL)
#define LNX_VIEWPOS F.CamPos.xyz
#define LNX_VIEW F.View
#define LNX_VIEWPROJ F.ViewProj
layout(set = 2, binding = 0, std430) readonly buffer GraphParams { vec4 u_GraphParams[]; };
layout(set = 1, binding = 0) uniform sampler2D u_GraphTex0;
layout(set = 1, binding = 1) uniform sampler2D u_GraphTex1;
layout(set = 1, binding = 2) uniform sampler2D u_GraphTex2;
layout(set = 1, binding = 3) uniform sampler2D u_GraphTex3;
layout(set = 1, binding = 4) uniform sampler2D u_GraphTex4;
layout(set = 1, binding = 5) uniform sampler2D u_GraphTex5;
layout(set = 1, binding = 6) uniform sampler2D u_GraphTex6;
layout(set = 1, binding = 7) uniform sampler2D u_GraphTex7;
layout(set = 1, binding = 8) uniform sampler2D u_GraphTex8;
layout(set = 1, binding = 9) uniform sampler2D u_GraphTex9;
layout(set = 1, binding = 10) uniform sampler2D u_GraphTex10;
layout(set = 1, binding = 11) uniform sampler2D u_GraphTex11;

#ifndef CUT
// (lib/shading.glsl) The face that is seen, toward the camera like the normal of the material
void SetFaceNormal(vec3 V) {
	vec3 n = cross(dFdx(vPos), dFdy(vPos));
	float l = length(n);
	gFaceN = l > 1e-20 ? n * ((dot(n, V) < 0.0 ? -1.0 : 1.0) / l) : vec3(0.0);
}
#endif

// Shader to RGB: full lighting of a closure
vec3 lnx_light(vec3 albedo, float metallic, float roughness, float specular, vec3 N, float ao) {
#ifdef CUT
	return vec3(0.0);   // (in a shadow map there is no light yet)
#else
	vec3 V = ViewDir(vPos);
	roughness = max(roughness, 0.045);
	vec3 F0 = mix(vec3(0.08 * specular), albedo, metallic);
	SetFaceNormal(V);
	return Shade(vPos, N, V, albedo, F0, metallic, roughness, ao);
#endif
}
