// Frame data, lights, shadow maps and mesh push constants shared by the scene passes

#version 450
layout(set = 0, binding = 0) uniform FrameData {
	mat4 View; mat4 Proj; mat4 ViewProj; mat4 InvViewProj;
	vec4 CamPos;
	vec4 EnvParams;    // x intensity, y rotation, z has env, w max mip
	ivec4 Counts;      // x lights, y 1 = refraction sees the environment (previews), z sun light index (-1 = none), w 1 = SSR draws mirror reflections
	mat4 LightViewProj;
	vec4 ShadowParams; // x enabled, y texel size (uv), z strength, w texel size (world)
	vec4 OutlineColor;
	vec4 Viewport;     // w, h, 1/w, 1/h
	vec4 Time;         // x seconds
	mat4 PrevViewProj; // last frame's camera (motion vectors; this frame's on the first one)
	vec4 Jitter;       // xy: sub-pixel offset of the meshes this frame, clip space (temporal anti-aliasing)
} F;
struct Light { vec4 PosRange; vec4 DirType; vec4 Color; vec4 Cone; vec4 Axis; };   // area: DirType.xyz / Axis.xyz = box half axes X / Y, Cone.x = half Z
layout(set = 0, binding = 1, std430) readonly buffer Lights { Light L[]; };
// Skinning matrices, then last frame's model matrices (P.PrevModel indexes them)
layout(set = 0, binding = 2, std430) readonly buffer Bones { mat4 B[]; };
struct Material { vec4 Albedo; vec4 Emission; vec4 Params; ivec4 Maps; ivec4 Maps2; vec4 UV; vec4 Subsurface; vec4 Extra; };
layout(set = 0, binding = 3, std430) readonly buffer Materials { Material M[]; };
layout(set = 0, binding = 4) uniform sampler2D uEnv;
layout(set = 0, binding = 5) uniform sampler2DShadow uShadow;
// Point / spot light shadows: tiles of one atlas (point lights: 6 tiles, +X -X +Y -Y +Z -Z)
struct LocalShadow { mat4 VP; vec4 Rect; };   // Rect: atlas uv offset (xy) and size (zw)
layout(set = 0, binding = 7, std430) readonly buffer LocalShadows { LocalShadow LS[]; };
layout(set = 0, binding = 8) uniform sampler2DShadow uLocalShadow;
// Surface to viewer (orthographic cameras: the same direction everywhere)
vec3 ViewDir(vec3 p) { return F.Proj[3][3] > 0.5 ? normalize(vec3(F.View[0][2], F.View[1][2], F.View[2][2])) : normalize(F.CamPos.xyz - p); }
layout(set = 0, binding = 6) uniform sampler2D uSceneColor;   // opaque scene (mipmapped) for refraction
layout(push_constant) uniform Push { mat4 Model; int Material; int Entity; int BoneOffset; int Skinned; int PrevModel; } P;   // PrevModel: -1 = did not move
const float PI = 3.14159265359;
