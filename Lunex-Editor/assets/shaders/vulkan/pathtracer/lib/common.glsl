// Scene data shared by every stage of the path tracer: bindings, payloads, random numbers, frame constants

#version 460
#extension GL_EXT_ray_tracing : require
#extension GL_EXT_ray_query : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference2 : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_shader_image_load_formatted : require
#ifdef REORDER
#extension GL_NV_shader_invocation_reorder : require
#endif
#ifdef PT_CLOCK
// What the parts of a pass take (time of the threads, the waiting included): audits only
#extension GL_EXT_shader_realtime_clock : require
#define TNOW() clockRealtime2x32EXT().x
#else
#define TNOW() 0u
#endif
const float PI = 3.14159265359;

#include "../../shared/traced_scene.glsl"
struct EmissiveLight { int Instance; uint Triangles; float Cdf; float Prob; float Radiance; vec3 Color; float Uniform; uint Trail; };   // Trail: tree it is in, way down it, a bit per level
struct LightNode { vec4 Sphere; float Power; int Child; };   // center, radius squared; Child: the first of two, or ~light   // Uniform: the same light everywhere (Color)
struct Light { vec4 PosRange; vec4 DirType; vec4 Color; vec4 Cone; vec4 Axis; };   // Cone.w: 1 = no shadows, Axis.w: radius of the mesh around the light
struct Material { vec4 Albedo; vec4 Emission; vec4 Params; ivec4 Maps; ivec4 Maps2; vec4 UV; vec4 Subsurface; vec4 Extra; };

#ifdef PT_TRACE
layout(set = 0, binding = 0) uniform accelerationStructureEXT uScene;
#endif
layout(set = 0, binding = 1, std430) readonly buffer FrameData {
	mat4 View; mat4 Proj; mat4 ViewProj; mat4 InvViewProj; mat4 PrevViewProj;
	vec4 CamPos;       // w 1 = orthographic
	vec4 CamRight;     // w lens radius
	vec4 CamUp;        // w focus distance
	vec4 CamForward;   // w aperture blades (0 = circle)
	vec4 PrevCamPos;
	vec4 Env;          // intensity, rotation, has map, mips
	vec4 EnvDist;      // w, h of the distribution, integral, light scale
	ivec4 Counts;      // punctual lights, emissive instances, lights incl. boxes, seed frame
	ivec4 Quality;     // bounces, samples, flags, debug view
	vec4 Params;       // indirect clamp, sun cos angle, light radius, emissive light intensity
	vec4 Size;         // w, h, 1/w, 1/h
	vec4 Jitter;       // xy pixels, seconds, pixel scale (render scale)
	vec4 Background;   // a 1 = the sky is drawn
	ivec4 Accum;       // first sample index, samples already accumulated, write accumulation, lens on
	vec4 PixelCone;    // x cone width at distance 0, y spread per unit
	vec4 Ray0, RayDX, RayDY;          // unnormalized direction of pixel (x, y) = Ray0 + x RayDX + y RayDY
	vec4 PrevRay0, PrevRayDX, PrevRayDY;
	vec4 Filter;       // history test threshold, its width, shadow rays per vertex (0 = one per kind of light), detail of the filter
	vec4 Cache;        // radiance cache: voxel size per unit of distance, smallest voxel, samples to trust it, longest history
	vec4 Out;          // size of the final image (the traced one may be smaller), 1 / size
	vec4 Caustic;      // photons: radius (0 = none this frame), 1 / cell, how many, light the paths keep
	vec4 Caustic2;     // light + object pairs, reservoirs of the last frame valid
	vec4 Adapt;        // more paths of a pixel: per unit of error, at most (0 = off), first index of their sequence, history valid
	vec4 Adapt2;       // records of those paths and of the second paths of glass, 1 / exposure (limits are of the picture, not of the units of the scene), second paths go on in the split passes, records of the ways through glass
	vec4 Adapt3;       // light that needs materials: how much may be kept, threads of the general path when each is a sample, bounces shaded in compute: how many, waves
	// Air of the scene (World Volume; the raster's frame.glsl has the same four)
	vec4 VolScatter;   // rgb scattering per unit, w anisotropy
	vec4 VolAbsorb;    // rgb absorption per unit, w 1 = enabled
	vec4 VolEmission;  // rgb emission per unit, w distance it reaches
	vec4 VolHeight;    // x full density below it, y falloff above it (per unit), z local volumes, w decals
	// Clouds of the sky (the raster's frame.glsl has the same three)
	vec4 CloudMap;     // their shadow: xy its center (world xz), z 1 / its size, w height of their base
	vec4 CloudSun;     // xyz toward the sun, w strength (0 = none)
	vec4 CloudInfo;    // x index of the light, y height of their top, z 1 = uCloudDome holds them
	// Smoke (gas domains, particles): its shadow, as in the raster's frame.glsl. SmokeInfo.w: gas domains the paths cross (lib/gas.glsl)
	mat4 SmokeMap; vec4 SmokeInfo;
} F;
vec3 pixelRay(vec2 p) { return normalize(F.Ray0.xyz + F.RayDX.xyz * p.x + F.RayDY.xyz * p.y); }
vec3 prevPixelRay(vec2 p) { return normalize(F.PrevRay0.xyz + F.PrevRayDX.xyz * p.x + F.PrevRayDY.xyz * p.y); }
const int FLAG_TINTED_SHADOWS = 1;
const int FLAG_NO_EMISSIVE_LIGHT = 2;
const int FLAG_TEMPORAL = 256, FLAG_REPROJECT = 512, FLAG_REJECT = 1024, FLAG_SPATIAL = 2048, FLAG_VARIANCE = 4096, FLAG_TAA = 8192, FLAG_ANTILAG = 16384, FLAG_IDS = 32768, FLAG_CACHE = 65536, FLAG_SKIP_SHADING = 131072, FLAG_CAUSTICS = 262144, FLAG_THROUGH = 524288, FLAG_DIRECT = 1048576, FLAG_REUSE = 2097152, FLAG_LIGHT_TREE = 4194304;
// Guides of the denoiser (PathTracerConfig::DenoiseGuides): without them it filters across normals / textures
const int FLAG_GUIDE_NO_NORMAL = 8388608, FLAG_GUIDE_NO_ALBEDO = 16777216;
// The albedo the light is divided by before filtering (and multiplied back after): 1 without the albedo guide
vec3 guideAlbedo(vec3 albedo) { return (F.Quality.z & FLAG_GUIDE_NO_ALBEDO) != 0 ? vec3(1.0) : albedo; }
// Normal agreement of two pixels for the filter weights: always full without the normal guide
float guideNormalDot(vec3 a, vec3 b) { return (F.Quality.z & FLAG_GUIDE_NO_NORMAL) != 0 ? 1.0 : dot(a, b); }
layout(set = 0, binding = 2, std430) readonly buffer LightB { Light L[]; };
layout(set = 0, binding = 3, std430) readonly buffer InstanceB { Instance I[]; };
layout(set = 0, binding = 4, std430) readonly buffer MaterialB { Material M[]; };
layout(set = 0, binding = 5, scalar) readonly buffer EmissiveB { EmissiveLight EL[]; };
layout(set = 0, binding = 24, scalar) readonly buffer LightTreeB { LightNode LN[]; };
layout(set = 0, binding = 6) uniform sampler2D uEnv;
layout(set = 0, binding = 7, scalar) readonly buffer EnvB { float EnvCdf[]; };   // (after the table of random numbers)
const int ENV_AT = 1536;   // marginal (h), conditional rows (w each), density of every texel, where the searches start (marginal, rows)
layout(set = 0, binding = 8) uniform image2D uImg[44];
layout(set = 0, binding = 9) uniform sampler2D uTexImg[44];
layout(set = 1, binding = 0) uniform sampler2D uTextures[];

const int IMG_DIFF = 0, IMG_SPEC = 1, IMG_EMIT = 2, IMG_DALB = 3, IMG_SALB = 4, IMG_GUIDE0 = 5, IMG_GUIDE1 = 6, IMG_MOTION = 7;
const int IMG_DHIST0 = 8, IMG_DHIST1 = 9, IMG_SHIST0 = 10, IMG_SHIST1 = 11, IMG_MOM0 = 12, IMG_MOM1 = 13;
const int IMG_DFIL0 = 14, IMG_DFIL1 = 15, IMG_SFIL0 = 16, IMG_SFIL1 = 17, IMG_ACCUM = 18, IMG_TAA0 = 19, IMG_TAA1 = 20, IMG_OUT = 21, IMG_AUX = 22;
const int IMG_STAT0 = 23, IMG_FASTD0 = 25, IMG_FASTS0 = 27, IMG_CHANGED = 29, IMG_CHANGES = 30, IMG_COMP = 31;
const int IMG_SUN = 32, IMG_SUNH0 = 33, IMG_SUNH1 = 34, IMG_SUNF = 35, IMG_FG0 = 36, IMG_FG1 = 37, IMG_CHANGE = 38, IMG_BOOK0 = 39, IMG_BOOK1 = 40;   // diffuse light straight from sun, point and spot lights: almost no noise, its own short filter
// What DLSS ray reconstruction reads (dlss/guides.comp), in images of the Lunex filter: one or the other denoises a frame
const int IMG_RR_COLOR = IMG_COMP, IMG_RR_DALB = IMG_DFIL0, IMG_RR_SALB = IMG_SFIL0, IMG_RR_NORMAL = IMG_DFIL1, IMG_RR_DEPTH = IMG_FG0;

float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
float max3(vec3 c) { return max(c.r, max(c.g, c.b)); }
vec2 octEncode(vec3 n) {
	n /= abs(n.x) + abs(n.y) + abs(n.z);
	vec2 s = vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
	return n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * s;
}
vec3 octDecode(vec2 e) {
	vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
	float t = max(-n.z, 0.0);
	n.xy += vec2(n.x >= 0.0 ? -t : t, n.y >= 0.0 ? -t : t);
	return normalize(n);
}
// 15 + 14 bits and never a NaN or a denormal: bit 30 is 0, bit 29 is 1
uint packGuideNormal(vec3 n) { vec2 o = clamp(octEncode(n) * 0.5 + 0.5, 0.0, 1.0); return uint(o.x * 32767.0 + 0.5) | (uint(o.y * 16383.0 + 0.5) << 15) | (1u << 29); }
vec4 makeGuide(vec3 n, float rough, float dist, float identity) { return vec4(uintBitsToFloat(packGuideNormal(n)), rough, dist, identity); }
uint packDir(vec3 n) { return packSnorm2x16(octEncode(n)); }
vec3 unpackDir(uint p) { return octDecode(unpackSnorm2x16(p)); }
// The same surface, in 8 bits (1...256, 0 = none): goes with the motion, for the filter
float identityHash(float identity) { uint h = floatBitsToUint(identity); h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; return identity > 0.0 ? float((h >> 8) & 255u) + 1.0 : 0.0; }
vec3 guideNormal(vec4 g) { uint b = floatBitsToUint(g.x); return octDecode(vec2(float(b & 32767u) / 32767.0, float((b >> 15) & 16383u) / 16383.0) * 2.0 - 1.0); }
void basis(vec3 n, out vec3 t, out vec3 b) {
	float s = n.z >= 0.0 ? 1.0 : -1.0;
	float a = -1.0 / (s + n.z), c = n.x * n.y * a;
	t = vec3(1.0 + s * n.x * n.x * a, s * c, -s * n.x);
	b = vec3(c, s + n.y * n.y * a, -n.y);
}
// Self-intersection free origin (Waechter & Binder)
vec3 offsetRay(vec3 p, vec3 n) {
	ivec3 oi = ivec3(256.0 * n);
	vec3 pi = vec3(intBitsToFloat(floatBitsToInt(p.x) + (p.x < 0.0 ? -oi.x : oi.x)),
		intBitsToFloat(floatBitsToInt(p.y) + (p.y < 0.0 ? -oi.y : oi.y)),
		intBitsToFloat(floatBitsToInt(p.z) + (p.z < 0.0 ? -oi.z : oi.z)));
	const float origin = 1.0 / 32.0, scale = 1.0 / 65536.0;
	return vec3(abs(p.x) < origin ? p.x + scale * n.x : pi.x, abs(p.y) < origin ? p.y + scale * n.y : pi.y, abs(p.z) < origin ? p.z + scale * n.z : pi.z);
}
uint hashU(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
uint hashCombine(uint s, uint v) { return s ^ (v * 0x9e3779b9u + (s << 6) + (s >> 2)); }

vec3 envRotate(vec3 d) { float c = cos(F.Env.y), s = sin(F.Env.y); return vec3(c * d.x - s * d.z, d.y, s * d.x + c * d.z); }
vec3 envUnrotate(vec3 r) { float c = cos(F.Env.y), s = sin(F.Env.y); return vec3(c * r.x + s * r.z, r.y, -s * r.x + c * r.z); }
vec2 envUV(vec3 d) { vec3 r = envRotate(d); return vec2(atan(r.z, r.x) / (2.0 * PI) + 0.5, acos(clamp(r.y, -1.0, 1.0)) / PI); }
vec3 envSky(vec3 d, float lod) {
	if (F.Env.z < 0.5) return mix(vec3(0.25, 0.22, 0.2), vec3(0.45, 0.6, 0.85), clamp(d.y * 0.5 + 0.5, 0.0, 1.0));
	return textureLod(uEnv, envUV(d), lod).rgb * F.Env.x;
}

// The sky with its clouds over it: what lights and what is reflected. The camera sees envSky, and the clouds are laid over the image
#include "../../shared/cloud_dome.glsl"
layout(set = 0, binding = 30) uniform sampler3D uCloudDome;
layout(set = 0, binding = 31) uniform sampler3D uCloudShadow;
vec3 envSeen(vec3 d, float lod) {
	vec3 sky = envSky(d, lod);
	if (F.CloudInfo.z < 0.5) return sky;
	vec4 clouds = DomeClouds(uCloudDome, d, F.Env.z < 0.5 ? 0.0 : PI * exp2(lod) / float(textureSize(uEnv, 0).x));
	return sky * clouds.a + clouds.rgb / max(F.EnvDist.w, 1e-3);   // (who reads it multiplies by the scale of the sky)
}
// Light of the sun that the clouds let through to p (CloudShadow of raster/lib/shading.glsl)
float cloudShadow(int light, vec3 p) {
	if (F.CloudSun.w <= 0.0 || light != int(F.CloudInfo.x) || p.y >= F.CloudInfo.y) return 1.0;
	vec2 at = p.xz + F.CloudSun.xz * (F.CloudMap.w - p.y) / max(F.CloudSun.y, 0.08);
	vec2 uv = (at - F.CloudMap.xy) * F.CloudMap.z;
	float inside = 1.0 - smoothstep(0.4, 0.5, max(abs(uv.x), abs(uv.y)));
	float over = clamp((p.y - F.CloudMap.w) / max(F.CloudInfo.y - F.CloudMap.w, 1.0), 0.0, 1.0);
	return mix(1.0, textureLod(uCloudShadow, vec3(uv + 0.5, 0.5), 0.0).r, F.CloudSun.w * inside * (1.0 - over));
}

layout(set = 0, binding = 34) uniform sampler2D uSmokeShadow;
#include "../../shared/smoke_shadow.glsl"

// What a ray brings back: the surface packed (material stages write it, raygen reads it)
// In: d[0] ray kind + depth, d[1] cone width, d[2] cone spread, d[3] seed
struct HitPayload { float t; int inst; int prim; uint bary; uint d[27]; };
struct ShadowPayload { vec3 T; int hit; uint seed;
#ifdef PT_CLOCK
	uint ticks;
#endif
};
struct EmissionQuery { vec3 value; int inst; vec3 from; int prim; vec2 bary; float cone; };   // out: light, and the alpha in `from`
// (prim -1, or -2 without its bumps: the material of a decal at the point `value`, see STAGE_CALL of material/hit_main.glsl)
const uint MASK_RADIANCE = 1u, MASK_SHADOW = 2u, MASK_DECAL = 4u;   // glass is there twice: opaque for the rays that look for surfaces, not for those that look for light
const uint RAY_CAMERA = 1u, RAY_DIFFUSE = 2u, RAY_GLOSSY = 4u, RAY_SINGULAR = 8u, RAY_REFLECTION = 16u, RAY_TRANSMISSION = 32u, RAY_SHADOW = 64u;
