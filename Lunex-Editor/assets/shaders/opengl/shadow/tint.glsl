#version 450 core

// ============================================================================
// SHADOW TINT SHADER - glass / transmissive casters (OpenGL renderer)
// Writes the depth of the transmissive surface nearest to the light and the color of the
// light it lets through. Lighting multiplies the light by that color behind the surface.
// ============================================================================

#ifdef VERTEX

layout(location = 0) in vec3 a_Position;
layout(location = 9) in vec4 a_Color;        // how the wind moves a plant
layout(location = 6) in ivec4 a_BoneIDs;
layout(location = 7) in vec4  a_BoneWeights;
layout(location = 10) in ivec4 a_BoneIDs2;   // influences 4-7
layout(location = 11) in vec4  a_BoneWeights2;

layout(std430, binding = 4) readonly buffer BoneMatrices {
	mat4 u_Bones[];
};

layout(std140, binding = 6) uniform ShadowDepthData {
	mat4 u_LightVP;
	mat4 u_Model;
	vec4 _lightPosAndRange;
	int  u_Skinned;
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

void main() {
	vec4 world = u_Model * (GetSkinMatrix() * vec4(a_Position, 1.0));
	if (u_Skinned == 2) world.xyz += PlantWind(u_Bones[0][0], world.xyz, u_Model[3].xyz, length(u_Model[1].xyz), a_Color);
	gl_Position = u_LightVP * world;
}

#elif defined(FRAGMENT)

layout(std140, binding = 6) uniform ShadowDepthData {
	mat4 u_LightVP;
	mat4 u_Model;
	vec4 _lightPosAndRange;
	int  u_Skinned;
	vec4 u_Tint;
};

layout(location = 0) out vec4 o_Tint;

void main() {
	o_Tint = vec4(clamp(u_Tint.rgb, 0.0, 1.0), 1.0);
}

#endif
