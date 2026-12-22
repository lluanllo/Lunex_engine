// Skinning attributes and matrix: 8 influences per vertex (influences 0-3 at locations 6 / 7,
// 4-7 at 10 / 11; BoneVertex of GpuMeshCache). Include after common.glsl, with SKINNED defined.

#ifdef SKINNED
layout(location = 6) in ivec4 aBones;
layout(location = 7) in vec4 aWeights;
layout(location = 10) in ivec4 aBones2;
layout(location = 11) in vec4 aWeights2;

#include "dualquat.glsl"

// The blend of the bones (offset: first bone of this draw): linear, or dual quaternions
// when the character preserves volume
mat4 SkinMatrix(int offset) {
	if (IsDualQuat(B[offset + aBones.x])) {
		DualBlend o = DualStart();
		for (int k = 0; k < 4; k++) DualAdd(o, B[offset + aBones[k]], aWeights[k]);
		for (int k = 0; k < 4; k++) DualAdd(o, B[offset + aBones2[k]], aWeights2[k]);
		return DualMatrix(o);
	}
	return aWeights.x * B[offset + aBones.x] + aWeights.y * B[offset + aBones.y] +
	       aWeights.z * B[offset + aBones.z] + aWeights.w * B[offset + aBones.w] +
	       aWeights2.x * B[offset + aBones2.x] + aWeights2.y * B[offset + aBones2.y] +
	       aWeights2.z * B[offset + aBones2.z] + aWeights2.w * B[offset + aBones2.w];
}

float SkinWeightTotal() {
	return dot(aWeights, vec4(1.0)) + dot(aWeights2, vec4(1.0));
}

// Weight of one bone (the weight paint view)
float SkinWeightOf(int bone) {
	float w = 0.0;
	for (int k = 0; k < 4; k++) {
		if (aBones[k] == bone) w += aWeights[k];
		if (aBones2[k] == bone) w += aWeights2[k];
	}
	return w;
}
#endif
