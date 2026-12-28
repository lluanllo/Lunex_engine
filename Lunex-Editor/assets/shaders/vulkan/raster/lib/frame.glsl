// Set 0 of every scene pass: frame data, lights, environment and shadow maps.
// Screen-space passes include it alone (they push their own constants); mesh passes take common.glsl

#version 460
#ifdef TRACED   // (rays against the scene: shared/traced_scene.glsl)
#extension GL_EXT_ray_query : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference2 : require
#extension GL_EXT_scalar_block_layout : require
#endif
#if defined(ADDRESSES) || defined(VOXEL)   // (buffers by their address)
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#endif
#ifdef COMPUTE
#define PIXEL_POS (vec2(gl_GlobalInvocationID.xy) + 0.5)   // (compute shaders read the same libraries)
#else
#define PIXEL_POS gl_FragCoord.xy
#endif
layout(set = 0, binding = 0) uniform FrameData {
	mat4 View; mat4 Proj; mat4 ViewProj; mat4 InvViewProj;
	vec4 CamPos;
	vec4 EnvParams;    // x intensity, y rotation, z has env, w max mip
	ivec4 Counts;      // x lights, y 1 = refraction sees the environment (previews), z sun light index (-1 = none), w 1 = SSR draws mirror reflections
	mat4 SunCascades[4]; // light clip space of each cascade of the sun (lib/sun_shadow.glsl)
	vec4 CascadeFar;     // view depth where each ends
	vec4 CascadeTexel;   // world size of a texel of each
	vec4 CascadeDepth;   // world depth of each (shadow map 0..1)
	vec4 ShadowParams;   // x cascades (0 = no sun shadow), y atlas texel (uv), z strength, w tan of the sun's angular radius
	vec4 OutlineColor;
	vec4 Viewport;     // w, h, 1/w, 1/h
	vec4 Time;         // x seconds
	mat4 PrevViewProj; // last frame's camera (motion vectors; this frame's on the first one)
	vec4 Jitter;       // xy: sub-pixel offset of the meshes this frame, clip space (temporal anti-aliasing); z: mip bias of the materials (drawn smaller than shown)
	// World volume (lib/fog_grid.glsl)
	vec4 VolScatter;   // rgb scattering per unit, w anisotropy
	vec4 VolAbsorb;    // rgb absorption per unit, w 1 = enabled
	vec4 VolEmission;  // rgb emission per unit, w distance it reaches
	vec4 VolHeight;    // x full density below it, y falloff above it (per unit)
	vec4 EnvSH[9];      // diffuse light of the environment (Renderer/Lighting/IrradianceSH), lib/shading.glsl EnvIrradiance
	vec4 ContactShadow; // x length (world, 0 = off), y thickness, z strength, w 1 = thin things are thin (lib/contact_shadow.glsl)
	vec4 Clusters;      // lights per cluster of the view: cols, rows, slices, w 1 = in use (ClusterLights)
	vec4 ClusterDepth;  // x near, y slices / log(far / near)
	// Light probes around the camera (lib/probes.glsl)
	vec4 ProbeGrid;     // xyz probes per axis, w 1 = in use
	vec4 ProbeOrigin[3];   // per cascade: xyz first cell of its grid (cell of p: floor(p / spacing)), w spacing
	vec4 ProbeParams;   // x tiles per atlas row, y normal bias, z view bias (in spacings)
	vec4 Caustics;      // x 1 = the photon map is bound (lib/caustics.glsl)
	// Shadow of the clouds (CloudShadow, lib/shading.glsl)
	vec4 CloudMap;      // xy its center (world xz), z 1 / its size, w height of the clouds' base
	vec4 CloudSun;      // xyz toward the sun, w strength (0 = no clouds)
	vec4 CloudInfo;     // x index of the light, y height of the clouds' top, z 1 = the map of the clouds all around is filled (SkySeen)
	// Shadow of the smoke (SmokeShadow, lib/shading.glsl)
	mat4 SmokeMap;      // world to its map: xy -1..1, z meters along the light
	vec4 SmokeInfo;     // x index of the light, y 1 = in use, z thinnest smoke it can tell (meters)
	// Lightning in the clouds (Sky/Lightning)
	vec4 Flash;         // rgb its light now, w 1 = there is one, maybe about to begin
	vec4 FlashAt;       // xyz where it is
	vec4 FlashFoot;     // xyz where its bolt ends, w its seed (below 0: no bolt)
	vec4 CloudPainted;  // the painted map of the clouds (lib/clouds.glsl): xy its center (world xz), z 1 / its size, w 1 = there is one
} F;
struct Light { vec4 PosRange; vec4 DirType; vec4 Color; vec4 Cone; vec4 Axis; };   // area: DirType.xyz / Axis.xyz = box half axes X / Y, Cone.x = half Z
layout(set = 0, binding = 1, std430) readonly buffer Lights { Light L[]; };
layout(set = 0, binding = 4) uniform sampler2D uEnv;
layout(set = 0, binding = 5) uniform sampler2DShadow uShadow;
layout(set = 0, binding = 9) uniform sampler2D uShadowDepth;   // the same atlas, its depths (penumbra search)
// Point / spot light shadows: tiles of one atlas (point lights: 6 tiles, +X -X +Y -Y +Z -Z)
struct LocalShadow { mat4 VP; vec4 Rect; };   // Rect: atlas uv offset (xy) and size (zw)
layout(set = 0, binding = 7, std430) readonly buffer LocalShadows { LocalShadow LS[]; };
layout(set = 0, binding = 8) uniform sampler2DShadow uLocalShadow;
// Lights that can reach each cluster of the view (Renderer/Lighting/LightClusters): per cluster (first, count), then light indices
layout(set = 0, binding = 10, std430) readonly buffer LightClusterData { uint LC[]; };
// Light probe atlases (lib/probes.glsl) and what each slot holds: xyz cell, w updates | 0x10000 inside an object;
// where its probe moved from the cell's centre
layout(set = 0, binding = 11) uniform sampler2D uProbeIrradiance;
layout(set = 0, binding = 12) uniform sampler2D uProbeDistance;
layout(set = 0, binding = 13) uniform sampler2D uProbeRadiance;
struct ProbeSlot { ivec4 Cell; vec4 Offset; };
layout(set = 0, binding = 14, std430) readonly buffer ProbeStates { ProbeSlot PS[]; };
const uint kAllLights = 0xffffffffu;
// The lights that can reach P (a point on screen): ClusterLight(first, k) for k < the count returned
int ClusterLights(vec3 P, out uint first) {
	first = kAllLights;
	if (F.Clusters.w < 0.5) return F.Counts.x;
	vec4 clip = F.ViewProj * vec4(P, 1.0);
	if (clip.w <= 1e-6) return F.Counts.x;
	ivec2 grid = ivec2(F.Clusters.xy);
	ivec2 tile = clamp(ivec2(floor((clip.xy / clip.w * 0.5 + 0.5) * F.Clusters.xy)), ivec2(0), grid - 1);
	int slice = 0;
	if (F.Clusters.z > 1.5) {
		float z = -(F.View * vec4(P, 1.0)).z;
		slice = clamp(int(floor(log(max(z, F.ClusterDepth.x) / F.ClusterDepth.x) * F.ClusterDepth.y)), 0, int(F.Clusters.z) - 1);
	}
	uint cluster = uint((slice * grid.y + tile.y) * grid.x + tile.x);
	first = LC[2u * cluster];
	return int(LC[2u * cluster + 1u]);
}
int ClusterLight(uint first, int k) { return first == kAllLights ? k : int(LC[first + uint(k)]); }
// Surface to viewer (orthographic cameras: the same direction everywhere)
vec3 ViewDir(vec3 p) { return F.Proj[3][3] > 0.5 ? normalize(vec3(F.View[0][2], F.View[1][2], F.View[2][2])) : normalize(F.CamPos.xyz - p); }
const float PI = 3.14159265359;
