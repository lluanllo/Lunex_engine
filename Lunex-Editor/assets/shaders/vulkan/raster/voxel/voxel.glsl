// Bricks of 4 x 4 x 4 voxels: foliage seen from far (Lunex/src/Renderer/Lod/MeshVoxels.h). Each one is drawn as the
// rectangle that covers it, and every pixel looks for the first voxel its ray meets.
// P.Model has where the bricks and the voxels of the mesh are; P.Skinned: 1 = depth is z / 2 + 1 / 2

#include "../../shared/octahedral.glsl"

struct Brick { vec3 Min; float Size; uvec2 Mask; uint First; float Sway; };
struct Voxel { uint Normal, UV, UV1, ColorA, ColorB; };
layout(buffer_reference, std430, buffer_reference_align = 8) readonly buffer BrickData { Brick Bricks[]; };
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer VoxelData { Voxel Voxels[]; };
Brick GetBrick(uint i) { return BrickData(floatBitsToUint(P.Model[0].xy)).Bricks[i]; }
Voxel GetVoxel(uint i) { return VoxelData(floatBitsToUint(P.Model[0].zw)).Voxels[i]; }

// From `a` to `b`, both in voxels from the corner of the brick. `at`: where between them it is met, `out_`: and left
bool TraceBrick(uvec2 mask, vec3 a, vec3 b, out ivec3 cell, out float at, out float left) {
	vec3 d = b - a;
	d = mix(d, vec3(1e-6), lessThan(abs(d), vec3(1e-6)));
	const vec3 inv = 1.0 / d, from = -a * inv, to = (4.0 - a) * inv, lo = min(from, to), hi = max(from, to);
	at = max(max(lo.x, lo.y), max(lo.z, 0.0));
	left = min(min(hi.x, hi.y), min(hi.z, 1.0));
	cell = ivec3(0);
	if (at > left) return false;
	cell = clamp(ivec3(floor(a + d * (at + 1e-5))), ivec3(0), ivec3(3));
	const ivec3 way = ivec3(sign(d));
	const vec3 stride = abs(inv);
	vec3 next = (vec3(cell) + max(vec3(way), vec3(0.0)) - a) * inv;
	for (int i = 0; i < 12; i++) {
		const int bit = cell.x + cell.y * 4 + cell.z * 16;
		const float nearest = min(next.x, min(next.y, next.z));
		if ((mask[bit >> 5] >> (bit & 31) & 1u) != 0u) { left = nearest; return true; }
		at = nearest;
		if (next.x <= nearest) { cell.x += way.x; next.x += stride.x; }
		else if (next.y <= nearest) { cell.y += way.y; next.y += stride.y; }
		else { cell.z += way.z; next.z += stride.z; }
		if (any(lessThan(cell, ivec3(0))) || any(greaterThan(cell, ivec3(3)))) return false;
	}
	return false;
}

// Depth at `t` of the way between both ends. `ends`: z and w of clip space at each
float DepthAt(vec4 ends, float t) {
	const float z = mix(ends.x, ends.z, t) / mix(ends.y, ends.w, t);
	return P.Skinned != 0 ? z * 0.5 + 0.5 : z;
}
