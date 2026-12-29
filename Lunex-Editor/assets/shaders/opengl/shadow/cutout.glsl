#version 450 core

// Shadow depth of what has holes: leaves, fences, what dissolves. The alpha of its material decides, as in the G-buffer
// (deferred/geometry.glsl). LNX_POINT: linear depth, for point lights

#ifdef VERTEX

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Normal;
layout(location = 2) in vec2 a_TexCoords;
layout(location = 3) in vec3 a_Tangent;
layout(location = 4) in vec3 a_Bitangent;
layout(location = 6) in ivec4 a_BoneIDs;
layout(location = 7) in vec4  a_BoneWeights;
layout(location = 8) in vec2 a_TexCoords1;
layout(location = 9) in vec4 a_Color;
layout(location = 10) in ivec4 a_BoneIDs2;   // influences 4-7
layout(location = 11) in vec4  a_BoneWeights2;

layout(std430, binding = 4) readonly buffer BoneMatrices {
	mat4 u_Bones[];
};

layout(std140, binding = 6) uniform ShadowDepthData {
	mat4 u_LightVP;
	mat4 u_Model;
	vec4 u_LightPosAndRange;   // xyz = position, w = range
	int  u_Skinned;
	float u_Entity;
	vec4 u_Tint;
};

#include "../../shared/nature_wind.glsl"
#include "../lib/dualquat.glsl"
mat4 GetSkinMatrix() {
	if (u_Skinned != 1) return mat4(1.0);   // 2: a plant in the wind, whose record is u_Bones[0]
	if (dot(a_BoneWeights, vec4(1.0)) + dot(a_BoneWeights2, vec4(1.0)) <= 0.0) return mat4(1.0);   // unweighted: rigid
	if (IsDualQuat(u_Bones[a_BoneIDs.x])) {   // Preserve Volume
		DualBlend o = DualStart();
		for (int k = 0; k < 4; k++) DualAdd(o, u_Bones[a_BoneIDs[k]], a_BoneWeights[k]);
		for (int k = 0; k < 4; k++) DualAdd(o, u_Bones[a_BoneIDs2[k]], a_BoneWeights2[k]);
		return DualMatrix(o);
	}
	return a_BoneWeights.x * u_Bones[a_BoneIDs.x] + a_BoneWeights.y * u_Bones[a_BoneIDs.y] +
	       a_BoneWeights.z * u_Bones[a_BoneIDs.z] + a_BoneWeights.w * u_Bones[a_BoneIDs.w] +
	       a_BoneWeights2.x * u_Bones[a_BoneIDs2.x] + a_BoneWeights2.y * u_Bones[a_BoneIDs2.y] +
	       a_BoneWeights2.z * u_Bones[a_BoneIDs2.z] + a_BoneWeights2.w * u_Bones[a_BoneIDs2.w];
}

layout(location = 0) out vec3 v_Pos;
layout(location = 1) out vec2 v_UV;
layout(location = 2) out vec2 v_UV1;
layout(location = 3) out vec4 v_Color;
layout(location = 4) out mat3 v_TBN;

void main() {
	mat4 skin = GetSkinMatrix();
	vec4 world = u_Model * (skin * vec4(a_Position, 1.0));
	if (u_Skinned == 2) world.xyz += PlantWind(u_Bones[0][0], world.xyz, u_Model[3].xyz, length(u_Model[1].xyz), a_Color);
	v_Pos = world.xyz;
	v_UV = a_TexCoords;
	v_UV1 = a_TexCoords1;
	v_Color = a_Color;
	mat3 turn = transpose(inverse(mat3(u_Model))) * mat3(skin);
	vec3 N = normalize(turn * a_Normal), T = normalize(turn * a_Tangent);
	T = normalize(T - dot(T, N) * N);
	v_TBN = mat3(T, cross(N, T) * sign(dot(cross(a_Normal, a_Tangent), a_Bitangent)), N);
	gl_Position = u_LightVP * world;
}

#elif defined(FRAGMENT)

layout(std140, binding = 6) uniform ShadowDepthData {
	mat4 u_LightVP;
	mat4 u_Model;
	vec4 u_LightPosAndRange;   // xyz = position, w = range
	int  u_Skinned;
	float u_Entity;
	vec4 u_Tint;
};

layout(location = 0) in vec3 v_Pos;
layout(location = 1) in vec2 v_UV;
layout(location = 2) in vec2 v_UV1;
layout(location = 3) in vec4 v_Color;
layout(location = 4) in mat3 v_TBN;

#define LNX_UV v_UV
#define LNX_UV1 v_UV1
#define LNX_COLOR v_Color
#define LNX_POS v_Pos
#define LNX_NORMAL ((gl_FrontFacing ? 1.0 : -1.0) * normalize(v_TBN[2]))
#define LNX_TBN v_TBN

layout(std140, binding = 11) uniform GraphParams {
	vec4 u_GraphParams[512];   // [0].x = time
};
layout (binding = 0) uniform sampler2D u_GraphTex0;
layout (binding = 1) uniform sampler2D u_GraphTex1;
layout (binding = 2) uniform sampler2D u_GraphTex2;
layout (binding = 3) uniform sampler2D u_GraphTex3;
layout (binding = 4) uniform sampler2D u_GraphTex4;
layout (binding = 5) uniform sampler2D u_GraphTex5;
layout (binding = 6) uniform sampler2D u_GraphTex6;
layout (binding = 7) uniform sampler2D u_GraphTex7;
layout (binding = 12) uniform sampler2D u_GraphTex8;
layout (binding = 13) uniform sampler2D u_GraphTex9;
layout (binding = 14) uniform sampler2D u_GraphTex10;
layout (binding = 15) uniform sampler2D u_GraphTex11;

// (the camera of the view: what depends on it is as in the image)
layout(std140, binding = 0) uniform Camera { mat4 u_ViewProjection; mat4 u_View; mat4 u_Projection; vec3 u_ViewPos; float _cameraPad; } lnx_cam;
#define LNX_VIEWPOS lnx_cam.u_ViewPos
#define LNX_VIEW lnx_cam.u_View
#define LNX_VIEWPROJ lnx_cam.u_ViewProjection
#define LNX_MODEL u_Model
#define LNX_MODEL_INV inverse(u_Model)
#define LNX_OBJECT_ID u_Entity
#define LNX_OBJPOS (LNX_MODEL_INV * vec4(LNX_POS, 1.0)).xyz

vec3 lnx_light(vec3 albedo, float metallic, float roughness, float specular, vec3 N, float ao) { return albedo; }

// @LNX_GRAPH_CODE@

void main() {
	if (lnx_evaluate_graph().Alpha < 0.5) discard;
#ifdef LNX_POINT
	gl_FragDepth = clamp(length(v_Pos - u_LightPosAndRange.xyz) / u_LightPosAndRange.w, 0.0, 1.0);
#endif
}

#endif
