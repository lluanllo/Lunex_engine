// What a material gets when it is over bricks of voxels: VoxelBegin() finds the one of this pixel, or there is none, and
// fills vPos, vNormal, vUV... with the point of the surface that is in it (mesh_outputs.glsl, VOXEL)

#include "../voxel/voxel.glsl"

layout(location = 0) in vec3 vFrom;
layout(location = 1) in vec3 vTo;
layout(location = 2) flat in vec4 vEnds;
layout(location = 3) flat in vec3 vShift;
layout(location = 4) flat in uint vBrick;
layout(location = 9) flat in int vInstance;
layout(depth_greater) out float gl_FragDepth;

vec3 vPos, vNormal, vTangent, vBitangent;
vec2 vUV, vUV1;
vec4 vColor;

// (from one pixel to the next the images jump to another leaf: nothing says how large they are seen, and it is small)
float VoxelLod(ivec2 size) { return max(log2(float(max(size.x, size.y))) - 4.0, 0.0); }
#define VoxelTexture(image, uv) textureLod(image, uv, VoxelLod(textureSize(image, 0)))

void VoxelBegin() {
	const Brick b = GetBrick(vBrick);
	ivec3 cell;
	float at, left;
	if (!TraceBrick(b.Mask, vFrom, vTo, cell, at, left)) discard;
	gl_FragDepth = DepthAt(vEnds, at);
	const uint bit = uint(cell.x + cell.y * 4 + cell.z * 16);
	// (as many voxels before it as bits)
	const uint before = bit < 32u ? bitCount(b.Mask.x & ((1u << bit) - 1u)) : bitCount(b.Mask.x) + bitCount(b.Mask.y & ((1u << (bit - 32u)) - 1u));
	const Voxel v = GetVoxel(b.First + before);
	const mat4 model = Inst[vInstance].Model;
	vPos = (model * vec4(b.Min + mix(vFrom, vTo, at) * b.Size, 1.0)).xyz + vShift;
	// (= the inverse transposed, but for its length)
	const mat3 turn = mat3(cross(model[1].xyz, model[2].xyz), cross(model[2].xyz, model[0].xyz), cross(model[0].xyz, model[1].xyz));
	vNormal = normalize(turn * OctDecode(unpackSnorm2x16(v.Normal)));
	if (dot(vNormal, ViewDir(vPos)) < 0.0) vNormal = -vNormal;   // both sides of a leaf are seen
	vTangent = normalize(abs(vNormal.y) < 0.95 ? cross(vNormal, vec3(0.0, 1.0, 0.0)) : cross(vNormal, vec3(1.0, 0.0, 0.0)));
	vBitangent = cross(vNormal, vTangent);
	vUV = unpackHalf2x16(v.UV);
	vUV1 = unpackHalf2x16(v.UV1);
	vColor = vec4(unpackHalf2x16(v.ColorA), unpackHalf2x16(v.ColorB));
}
