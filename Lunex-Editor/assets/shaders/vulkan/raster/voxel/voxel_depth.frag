// Fragment: bricks of voxels into a shadow map

#include "../lib/common.glsl"
#include "voxel.glsl"

layout(location = 0) in vec3 vFrom;
layout(location = 1) in vec3 vTo;
layout(location = 2) flat in vec4 vEnds;
layout(location = 4) flat in uint vBrick;
layout(depth_greater) out float gl_FragDepth;
void main() {
	ivec3 cell;
	float at, left;
	if (!TraceBrick(GetBrick(vBrick).Mask, vFrom, vTo, cell, at, left)) discard;
	gl_FragDepth = DepthAt(vEnds, left);   // (where the ray leaves it: a voxel does not shadow itself)
}
