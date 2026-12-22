#version 450 core

// Wireframe view of the editor (WireframeRenderer): the triangles of a mesh drawn as lines in one color

layout(std140, binding = 8) uniform WireData {
	mat4 u_ViewProjection;
	mat4 u_Model;
	vec4 u_Color;
	int  u_Skinned;
};

#ifdef VERTEX

layout(location = 0) in vec3 a_Position;
layout(location = 6) in ivec4 a_BoneIDs;
layout(location = 7) in vec4  a_BoneWeights;
layout(location = 10) in ivec4 a_BoneIDs2;   // influences 4-7
layout(location = 11) in vec4  a_BoneWeights2;

// Bone palette of the mesh being drawn (only read when u_Skinned != 0)
layout(std430, binding = 4) readonly buffer BoneMatrices {
	mat4 u_Bones[];
};

#include "../lib/dualquat.glsl"
mat4 GetSkinMatrix() {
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
	vec4 position = vec4(a_Position, 1.0);
	if (u_Skinned != 0 && dot(a_BoneWeights, vec4(1.0)) + dot(a_BoneWeights2, vec4(1.0)) > 0.0) {   // unweighted: rigid
		position = GetSkinMatrix() * position;
	}
	gl_Position = u_ViewProjection * u_Model * position;
}

#elif defined(FRAGMENT)

layout(location = 0) out vec4 o_Color;

void main() {
	o_Color = u_Color;
}

#endif
