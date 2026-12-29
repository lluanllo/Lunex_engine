// Fragment: a color for each voxel, for the view of the editor that tells what is drawn

#include "../lib/common.glsl"
#include "voxel.glsl"

layout(location = 0) in vec3 vFrom;
layout(location = 1) in vec3 vTo;
layout(location = 2) flat in vec4 vEnds;
layout(location = 4) flat in uint vBrick;
layout(location = 0) out vec4 oColor;
uint Mix(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
void main() {
	ivec3 cell;
	float at, left;
	const Brick b = GetBrick(vBrick);
	if (!TraceBrick(b.Mask, vFrom, vTo, cell, at, left)) discard;
	gl_FragDepth = DepthAt(vEnds, at) - 1e-6;
	const uint h = Mix(vBrick * 64u + uint(cell.x + cell.y * 4 + cell.z * 16) + 1u);
	// (each size its tone: green, yellow, orange, red)
	const vec3 levels[5] = vec3[5](vec3(0.35, 0.75, 0.4), vec3(0.75, 0.8, 0.3), vec3(0.9, 0.6, 0.25), vec3(0.85, 0.35, 0.3), vec3(0.7, 0.3, 0.7));
	oColor = vec4(levels[int(mod(log2(b.Size) + 40.5, 5.0))] * (0.55 + 0.45 * float(h & 255u) / 255.0), 0.9);
}
