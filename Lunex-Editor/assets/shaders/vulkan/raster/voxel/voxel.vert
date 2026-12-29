// Vertex: a brick of voxels, four corners each (voxel.glsl)
// Compiled with: SUN or LOCAL (into a shadow map)

#include "../lib/common.glsl"
#include "../../../shared/nature_wind.glsl"
#include "voxel.glsl"

layout(location = 0) out vec3 vFrom;            // the ray of the pixel, in voxels from the corner of the brick
layout(location = 1) out vec3 vTo;
layout(location = 2) flat out vec4 vEnds;       // z and w of clip space at both
layout(location = 3) flat out vec3 vShift;      // what the wind moves it
layout(location = 4) flat out uint vBrick;
layout(location = 5) out vec4 vClip;            // of its middle: motion vectors
layout(location = 6) out vec4 vPrevClip;
layout(location = 9) flat out int vInstance;
void main() {
	vBrick = uint(gl_VertexIndex) >> 2;
	const int corner = gl_VertexIndex & 3;
	const Brick k = GetBrick(vBrick);
	vInstance = int(DrawIds[gl_InstanceIndex]);
	const Instance inst = Inst[vInstance];
	const mat4 model = inst.Model, prevModel = inst.Ids.z >= 0 ? B[inst.Ids.z] : inst.Model;
	const vec4 middle = vec4(k.Min + 2.0 * k.Size, 1.0);
	vec4 world = model * middle, before = prevModel * middle;
	vShift = vec3(0.0);
	if (inst.Ids.w >= 0) {
		const float scale = length(model[1].xyz);
		const vec4 color = vec4(k.Sway, 0.0, 0.0, 1.0);
		before.xyz += PlantWind(B[inst.Ids.w][1], before.xyz, prevModel[3].xyz, scale, color);
		vShift = PlantWind(B[inst.Ids.w][0], world.xyz, model[3].xyz, scale, color);
		world.xyz += vShift;
	}
#if defined(SUN)
	const mat4 view = F.SunCascades[P.Material];   // Material = cascade
#elif defined(LOCAL)
	const mat4 view = LS[P.Material].VP;           // Material = local shadow tile
#else
	const mat4 view = F.ViewProj;
#endif
	vClip = view * world;
	vPrevClip = F.PrevViewProj * before;
	// Half of the brick along each of its sides, in clip space
	const vec4 x = view * vec4(model[0].xyz * (2.0 * k.Size), 0.0), y = view * vec4(model[1].xyz * (2.0 * k.Size), 0.0), z = view * vec4(model[2].xyz * (2.0 * k.Size), 0.0);
	const vec2 depth = abs(x.zw) + abs(y.zw) + abs(z.zw);   // (z and w grow together, away from the eye)
	vEnds = vec4(vClip.zw - depth, vClip.zw + depth);
	if (vEnds.y <= 1e-5) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); vFrom = vTo = vec3(0.0); return; }
	vec2 low = vec2(1e30), high = vec2(-1e30);
	for (int i = 0; i < 8; i++) {
		const vec4 p = vClip + ((i & 1) != 0 ? x : -x) + ((i & 2) != 0 ? y : -y) + ((i & 4) != 0 ? z : -z);
		low = min(low, p.xy / p.w); high = max(high, p.xy / p.w);
	}
	const vec2 at = vec2((corner & 1) != 0 ? high.x : low.x, (corner & 2) != 0 ? high.y : low.y);
	// Where that point of the image is in the brick, at its nearest depth and at its farthest. At one depth it is linear
	// across the image, so what the pixels get in between is exact
	const mat3 back = inverse(mat3(x.xyz, y.xyz, z.xyz));
	vFrom = back * (vec3(at * vEnds.y, vEnds.x) - vClip.xyz) * 2.0 + 2.0;
	vTo = back * (vec3(at * vEnds.w, vEnds.z) - vClip.xyz) * 2.0 + 2.0;
	gl_Position = vec4(at, vEnds.x / vEnds.y, 1.0);
#if !defined(SUN) && !defined(LOCAL)
	gl_Position.xy += F.Jitter.xy;   // motion vectors stay without it
#endif
}
