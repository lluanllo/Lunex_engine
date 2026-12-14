// Vertex: meshes of the scene
// Compiled with: SKINNED (bones)

#include "../lib/common.glsl"

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec3 aTangent;
layout(location = 4) in vec3 aBitangent;
layout(location = 8) in vec2 aUV1;         // second UV set
layout(location = 9) in vec4 aColor;       // vertex color
#ifdef SKINNED
layout(location = 6) in ivec4 aBones;
layout(location = 7) in vec4 aWeights;
#endif
layout(location = 0) out vec3 vPos;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec2 vUV;
layout(location = 3) out vec3 vTangent;
layout(location = 4) out vec3 vBitangent;
layout(location = 5) out vec4 vClip;       // this frame and the last one: motion vectors
layout(location = 6) out vec4 vPrevClip;
layout(location = 7) out vec2 vUV1;
layout(location = 8) out vec4 vColor;
void main() {
	mat4 model = P.Model;
	mat4 prevModel = P.PrevModel >= 0 ? B[P.PrevModel] : P.Model;
#ifdef SKINNED
	mat4 skin = aWeights.x * B[P.BoneOffset + aBones.x] + aWeights.y * B[P.BoneOffset + aBones.y] +
	            aWeights.z * B[P.BoneOffset + aBones.z] + aWeights.w * B[P.BoneOffset + aBones.w];
	if (aWeights.x + aWeights.y + aWeights.z + aWeights.w > 0.0) {
		mat4 prevSkin = skin;   // last frame's pose: the motion of the animation itself
		if (P.PrevBones >= 0)
			prevSkin = aWeights.x * B[P.PrevBones + aBones.x] + aWeights.y * B[P.PrevBones + aBones.y] +
			           aWeights.z * B[P.PrevBones + aBones.z] + aWeights.w * B[P.PrevBones + aBones.w];
		model = model * skin;
		prevModel = prevModel * prevSkin;
	}
#endif
	vec4 world = model * vec4(aPos, 1.0);
	mat3 nm = transpose(inverse(mat3(model)));
	vPos = world.xyz;
	vNormal = normalize(nm * aNormal);
	vTangent = normalize(nm * aTangent);
	vBitangent = normalize(nm * aBitangent);
	vUV = aUV;
	vUV1 = aUV1;
	vColor = aColor;
	vClip = F.ViewProj * world;
	vPrevClip = F.PrevViewProj * (prevModel * vec4(aPos, 1.0));
	gl_Position = vClip + vec4(F.Jitter.xy * vClip.w, 0.0, 0.0);   // motion vectors stay without it
}
