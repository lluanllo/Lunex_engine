// Set 0 of every scene pass: frame data, lights, environment and shadow maps.
// Screen-space passes include it alone (they push their own constants); mesh passes take common.glsl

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
	// World volume (scene/volume.frag)
	vec4 VolScatter;   // rgb scattering per unit, w anisotropy
	vec4 VolAbsorb;    // rgb absorption per unit, w 1 = enabled
	vec4 VolEmission;  // rgb emission per unit, w distance it reaches
	vec4 VolHeight;    // x full density below it, y falloff above it (per unit)
	vec4 EnvSH[9];
	vec4 ContactShadow; // x length (world, 0 = off), y thickness, z strength (lib/contact_shadow.glsl)     // diffuse light of the environment (Renderer/Lighting/IrradianceSH), lib/shading.glsl EnvIrradiance
} F;
struct Light { vec4 PosRange; vec4 DirType; vec4 Color; vec4 Cone; vec4 Axis; };   // area: DirType.xyz / Axis.xyz = box half axes X / Y, Cone.x = half Z
layout(set = 0, binding = 1, std430) readonly buffer Lights { Light L[]; };
layout(set = 0, binding = 4) uniform sampler2D uEnv;
layout(set = 0, binding = 5) uniform sampler2DShadow uShadow;
// Point / spot light shadows: tiles of one atlas (point lights: 6 tiles, +X -X +Y -Y +Z -Z)
struct LocalShadow { mat4 VP; vec4 Rect; };   // Rect: atlas uv offset (xy) and size (zw)
layout(set = 0, binding = 7, std430) readonly buffer LocalShadows { LocalShadow LS[]; };
layout(set = 0, binding = 8) uniform sampler2DShadow uLocalShadow;
// Surface to viewer (orthographic cameras: the same direction everywhere)
vec3 ViewDir(vec3 p) { return F.Proj[3][3] > 0.5 ? normalize(vec3(F.View[0][2], F.View[1][2], F.View[2][2])) : normalize(F.CamPos.xyz - p); }
const float PI = 3.14159265359;
