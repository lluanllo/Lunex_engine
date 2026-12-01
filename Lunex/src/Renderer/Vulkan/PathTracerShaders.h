#pragma once

/**
 * @file PathTracerShaders.h
 * @brief GLSL of the Vulkan path tracer (compiled with shaderc at run time).
 *
 *  kCommon      scene data shared by every stage
 *  kMaterial*   hit stages of a material: surface reconstruction, what the node graph code needs
 *               (derivatives, textures, ray data) and the packing of its LnxBSDF in the payload
 *  kBsdf, kRaygen*  light transport
 *  kSkin, kTemporal, kAtrous, kResolve  compute passes
 *
 * (split in pieces: MSVC limits a single string literal to 16 KB)
 */

namespace Lunex::PathTracerShaders {

	inline const char* kCommon = R"GLSL(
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

struct Vertex { vec3 P; vec3 N; vec2 UV; vec3 T; vec3 B; int E; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer VertexRef { Vertex v[]; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer IndexRef { uvec3 i[]; };
// Aligned: a vec4 is one load, not four
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer ParamRef { vec4 v[]; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer CdfRef { float c[]; };   // of the triangles; then, for as many equal parts of [0, 1), where the search starts (integers)

struct Instance {
	mat4 Model; mat4 ModelInv; mat4 PrevModel;
	VertexRef Vertices; IndexRef Indices; VertexRef PrevVertices; ParamRef Params; CdfRef Cdf;
	int Material; int Entity; int Light; int Group;
	uint Tex[12];
	float Identity; float Pad;   // the same on every frame (history of other objects is not reused) | 1 = may emit, 2 = focuses light
};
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
} F;
vec3 pixelRay(vec2 p) { return normalize(F.Ray0.xyz + F.RayDX.xyz * p.x + F.RayDY.xyz * p.y); }
vec3 prevPixelRay(vec2 p) { return normalize(F.PrevRay0.xyz + F.PrevRayDX.xyz * p.x + F.PrevRayDY.xyz * p.y); }
const int FLAG_TINTED_SHADOWS = 1;
const int FLAG_NO_EMISSIVE_LIGHT = 2;
const int FLAG_TEMPORAL = 256, FLAG_REPROJECT = 512, FLAG_REJECT = 1024, FLAG_SPATIAL = 2048, FLAG_VARIANCE = 4096, FLAG_TAA = 8192, FLAG_ANTILAG = 16384, FLAG_IDS = 32768, FLAG_CACHE = 65536, FLAG_SKIP_SHADING = 131072, FLAG_CAUSTICS = 262144, FLAG_THROUGH = 524288, FLAG_DIRECT = 1048576, FLAG_REUSE = 2097152, FLAG_LIGHT_TREE = 4194304;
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

// What a ray brings back: the surface packed (material stages write it, raygen reads it)
// In: d[0] ray kind + depth, d[1] cone width, d[2] cone spread, d[3] seed
struct HitPayload { float t; int inst; int prim; uint bary; uint d[27]; };
struct ShadowPayload { vec3 T; int hit; uint seed;
#ifdef PT_CLOCK
	uint ticks;
#endif
};
struct EmissionQuery { vec3 value; int inst; vec3 from; int prim; vec2 bary; float cone; };   // out: light, and the alpha in `from`
const uint MASK_RADIANCE = 1u, MASK_SHADOW = 2u;   // glass is there twice: opaque for the rays that look for surfaces, not for those that look for light
const uint RAY_CAMERA = 1u, RAY_DIFFUSE = 2u, RAY_GLOSSY = 4u, RAY_SINGULAR = 8u, RAY_REFLECTION = 16u, RAY_TRANSMISSION = 32u, RAY_SHADOW = 64u;
)GLSL";

	// ============================================================================
	// MATERIALS
	// ============================================================================

	// Hit stages of every material, before the generated code
	inline const char* kMaterialHeader = R"GLSL(
#if defined(STAGE_CHIT) || defined(STAGE_AHIT)
layout(location = 0) rayPayloadInEXT HitPayload payload;
hitAttributeEXT vec2 attribs;
#elif defined(STAGE_SHADOW)
layout(location = 1) rayPayloadInEXT ShadowPayload shadow;
hitAttributeEXT vec2 attribs;
#elif defined(STAGE_CALL)
layout(location = 0) callableDataInEXT EmissionQuery query;
#endif

int gInst; Instance gI;
vec3 gP[3], gN[3], gT[3], gB[3]; vec2 gUV3[3];
vec3 gE1, gE2, gNg;                  // triangle edges, geometric normal (outwards)
bool gFront;
vec3 gPos, gNormal; vec2 gUV; mat3 gTBN;
vec3 gRayO, gRayD; float gRayT, gCone; uint gRayKind, gSeed; vec4 gFragCoord;
float gLod;
int gPass = 2, gSlot = 0;            // derivatives: 0 = shifted in x, 1 = shifted in y, 2 = the point itself
float gRandom() { gSeed = hashU(gSeed + 0x9e3779b9u); return float(gSeed >> 8) / 16777216.0; }

void lnxInterpolate(vec2 b) {
	vec3 w = vec3(1.0 - b.x - b.y, b.x, b.y);
	gPos = gP[0] * w.x + gP[1] * w.y + gP[2] * w.z;
	gUV = gUV3[0] * w.x + gUV3[1] * w.y + gUV3[2] * w.z;
	vec3 n = gN[0] * w.x + gN[1] * w.y + gN[2] * w.z;
	n = dot(n, n) > 1e-12 ? normalize(n) : normalize(gNg);
	gNormal = gFront ? n : -n;
	vec3 t = gT[0] * w.x + gT[1] * w.y + gT[2] * w.z, bt = gB[0] * w.x + gB[1] * w.y + gB[2] * w.z;
	gTBN = mat3(dot(t, t) > 1e-12 ? normalize(t) : vec3(1.0, 0.0, 0.0), dot(bt, bt) > 1e-12 ? normalize(bt) : vec3(0.0, 1.0, 0.0), gNormal);
}

void lnxSetup(int inst, int prim) {
	gInst = inst;
	gI = I[inst];
	uvec3 idx = gI.Indices.i[prim];
	mat3 nm = transpose(mat3(gI.ModelInv));
	for (int k = 0; k < 3; k++) {
		Vertex v = gI.Vertices.v[idx[k]];
		gP[k] = (gI.Model * vec4(v.P, 1.0)).xyz;
		vec3 n = nm * v.N, t = nm * v.T, b = nm * v.B;
		// (as long as in the mesh: the middle points of cut edges are shorter than 1, the interpolation does not notice them)
		gN[k] = n * (length(v.N) / max(length(n), 1e-12));
		gT[k] = t * (length(v.T) / max(length(t), 1e-12));
		gB[k] = b * (length(v.B) / max(length(b), 1e-12));
		gUV3[k] = v.UV;
	}
	gE1 = gP[1] - gP[0];
	gE2 = gP[2] - gP[0];
	gNg = cross(gE1, gE2);
	// Outwards is where the vertex normals say (inverted windings, mirrored objects)
	if (dot(gNg, gN[0] + gN[1] + gN[2]) < 0.0) gNg = -gNg;
}

// Footprint of the ray: texture detail and derivatives
void lnxFootprint(out vec2 dx, out vec2 dy) {
	float area = max(length(gNg), 1e-20);
	vec3 n = gNg / area;
	float facing = max(abs(dot(n, gRayD)), 0.05);
	vec2 u1 = gUV3[1] - gUV3[0], u2 = gUV3[2] - gUV3[0];
	float uvArea = abs(u1.x * u2.y - u1.y * u2.x);
	gLod = log2(max(gCone / sqrt(facing), 1e-9)) + 0.5 * log2(max(uvArea / area, 1e-20));
	vec3 ax, ay;
	if ((gRayKind & RAY_CAMERA) != 0u) { ax = F.CamRight.xyz; ay = F.CamUp.xyz; }
	else basis(gRayD, ax, ay);
	float d = dot(n, gRayD);
	d = abs(d) < 0.05 ? (d < 0.0 ? -0.05 : 0.05) : d;
	vec3 px = ax * gCone, py = ay * gCone;
	px -= gRayD * (dot(px, n) / d);
	py -= gRayD * (dot(py, n) / d);
	float d00 = dot(gE1, gE1), d01 = dot(gE1, gE2), d11 = dot(gE2, gE2);
	float inv = 1.0 / max(d00 * d11 - d01 * d01, 1e-24);
	dx = vec2(d11 * dot(px, gE1) - d01 * dot(px, gE2), d00 * dot(px, gE2) - d01 * dot(px, gE1)) * inv;
	dy = vec2(d11 * dot(py, gE1) - d01 * dot(py, gE2), d00 * dot(py, gE2) - d01 * dot(py, gE1)) * inv;
}
)GLSL";

	// What the generated code expects from a fragment shader
	inline const char* kMaterialGraph = R"GLSL(
#define LNX_RAYTRACING
#define LNX_UV gUV
#define LNX_POS gPos
#define LNX_NORMAL gNormal
#define LNX_TBN gTBN
#define LNX_VIEWPOS gRayO
#define LNX_CAMERAPOS F.CamPos.xyz
#define LNX_VIEW F.View
#define LNX_VIEWPROJ F.ViewProj
#define LNX_MODEL gI.Model
#define LNX_MODEL_INV gI.ModelInv
#define LNX_OBJECT_ID float(gI.Entity)
#define LNX_OBJPOS (gI.ModelInv * vec4(gPos, 1.0)).xyz
#define u_GraphParams gI.Params.v

// Screen derivatives: the graph runs shifted one pixel in x and in y, then at the point itself
vec4 gDeriv[24];
int lnxSlot() { int s = min(gSlot, 23); gSlot++; return s; }
vec4 lnxDerivative(vec4 v, int axis) {
	int s = lnxSlot();
	if (gPass == axis) { gDeriv[s] = v; return vec4(0.0); }
	return gPass == 2 ? gDeriv[s] - v : vec4(0.0);
}
float lnxDx(float v) { return lnxDerivative(vec4(v), 0).x; }
vec2 lnxDx(vec2 v) { return lnxDerivative(vec4(v, 0.0, 0.0), 0).xy; }
vec3 lnxDx(vec3 v) { return lnxDerivative(vec4(v, 0.0), 0).xyz; }
vec4 lnxDx(vec4 v) { return lnxDerivative(v, 0); }
float lnxDy(float v) { return lnxDerivative(vec4(v), 1).x; }
vec2 lnxDy(vec2 v) { return lnxDerivative(vec4(v, 0.0, 0.0), 1).xy; }
vec3 lnxDy(vec3 v) { return lnxDerivative(vec4(v, 0.0), 1).xyz; }
vec4 lnxDy(vec4 v) { return lnxDerivative(v, 1); }
float lnxFw(float v) { return abs(lnxDx(v)) + abs(lnxDy(v)); }
vec2 lnxFw(vec2 v) { return abs(lnxDx(v)) + abs(lnxDy(v)); }
vec3 lnxFw(vec3 v) { return abs(lnxDx(v)) + abs(lnxDy(v)); }
vec4 lnxFw(vec4 v) { return abs(lnxDx(v)) + abs(lnxDy(v)); }
#define dFdx lnxDx
#define dFdy lnxDy
#define fwidth lnxFw
#define dFdxFine lnxDx
#define dFdyFine lnxDy
#define dFdxCoarse lnxDx
#define dFdyCoarse lnxDy
#define fwidthFine lnxFw
#define fwidthCoarse lnxFw

// Textures: samplers are indices of the bindless array
vec4 lnxTexture(uint s, vec2 uv) {
	vec2 size = vec2(textureSize(uTextures[nonuniformEXT(s)], 0));
	return textureLod(uTextures[nonuniformEXT(s)], uv, max(gLod + 0.5 * log2(size.x * size.y), 0.0));
}
vec4 lnxTexture(uint s, vec2 uv, float bias) {
	vec2 size = vec2(textureSize(uTextures[nonuniformEXT(s)], 0));
	return textureLod(uTextures[nonuniformEXT(s)], uv, max(gLod + bias + 0.5 * log2(size.x * size.y), 0.0));
}
vec4 lnxTextureLod(uint s, vec2 uv, float lod) { return textureLod(uTextures[nonuniformEXT(s)], uv, lod); }
vec4 lnxTextureGrad(uint s, vec2 uv, vec2 dx, vec2 dy) { return lnxTexture(s, uv); }
vec4 lnxTexelFetch(uint s, ivec2 p, int lod) { return texelFetch(uTextures[nonuniformEXT(s)], p, lod); }
ivec2 lnxTextureSize(uint s, int lod) { return textureSize(uTextures[nonuniformEXT(s)], lod); }

// Any instance: position, normal of a ray query hit
void lnxQueryHit(int inst, int prim, vec2 b, out vec3 p, out vec3 n) {
	Instance o = I[inst];
	uvec3 idx = o.Indices.i[prim];
	vec3 w = vec3(1.0 - b.x - b.y, b);
	Vertex v0 = o.Vertices.v[idx.x], v1 = o.Vertices.v[idx.y], v2 = o.Vertices.v[idx.z];
	p = (o.Model * vec4(v0.P * w.x + v1.P * w.y + v2.P * w.z, 1.0)).xyz;
	n = transpose(mat3(o.ModelInv)) * (v0.N * w.x + v1.N * w.y + v2.N * w.z);
	n /= max(length(n), 1e-12);
}

// Ambient Occlusion node: white where nothing is within `dist`
float lnx_ao(vec3 n, float dist, bool inside, bool local) {
#ifdef STAGE_CHIT
	if (gPass != 2) return 1.0;
	if (inside) n = -n;
	vec3 t, b;
	basis(n, t, b);
	float open = 0.0;
	for (int i = 0; i < 2; i++) {
		float r = sqrt(gRandom()), a = gRandom() * 2.0 * PI;
		vec3 d = t * (r * cos(a)) + b * (r * sin(a)) + n * sqrt(max(1.0 - r * r, 0.0));
		rayQueryEXT q;
		rayQueryInitializeEXT(q, uScene, gl_RayFlagsNoOpaqueEXT, MASK_RADIANCE, offsetRay(gPos, n), 0.0, d, dist > 0.0 ? dist : 1e6);
		bool hit = false;
		while (rayQueryProceedEXT(q)) {
			if (rayQueryGetIntersectionTypeEXT(q, false) != gl_RayQueryCandidateIntersectionTriangleEXT) continue;
			if (local && rayQueryGetIntersectionInstanceCustomIndexEXT(q, false) != gInst) continue;
			hit = true;
			rayQueryTerminateEXT(q);
		}
		open += hit ? 0.0 : 0.5;
	}
	return open;
#else
	return 1.0;
#endif
}

// Bevel node: normals of the surface around the point, averaged
vec3 lnx_bevel(vec3 n, float radius, int samples) {
#ifdef STAGE_CHIT
	if (gPass != 2 || radius <= 0.0) return n;
	vec3 t, b, sum = vec3(0.0);
	basis(n, t, b);
	int rays = min(samples, 6);
	for (int i = 0; i < rays; i++) {
		// Probe across a disk perpendicular to the normal or one of the tangents (Cycles)
		float pick = gRandom();
		vec3 axis = pick < 0.5 ? n : pick < 0.75 ? t : b;
		vec3 u, v;
		basis(axis, u, v);
		float r = radius * sqrt(gRandom()), a = gRandom() * 2.0 * PI;
		vec3 o = gPos + u * (r * cos(a)) + v * (r * sin(a)) + axis * radius;
		rayQueryEXT q;
		rayQueryInitializeEXT(q, uScene, gl_RayFlagsNoOpaqueEXT, MASK_RADIANCE, o, 0.0, -axis, 2.0 * radius);
		while (rayQueryProceedEXT(q))
			if (rayQueryGetIntersectionTypeEXT(q, false) == gl_RayQueryCandidateIntersectionTriangleEXT && rayQueryGetIntersectionInstanceCustomIndexEXT(q, false) == gInst)
				rayQueryConfirmIntersectionEXT(q);
		if (rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionTriangleEXT) continue;
		vec3 hp, hn;
		lnxQueryHit(rayQueryGetIntersectionInstanceCustomIndexEXT(q, true), rayQueryGetIntersectionPrimitiveIndexEXT(q, true), rayQueryGetIntersectionBarycentricsEXT(q, true), hp, hn);
		if (!gFront) hn = -hn;
		if (distance(hp, gPos) > radius) continue;
		sum += hn * abs(dot(hn, axis));
	}
	return dot(sum, sum) > 1e-8 ? normalize(sum) : n;
#else
	return n;
#endif
}

float lnx_wireframe(float size, bool pixels) {
	float area2 = length(gNg);
	vec2 e0 = vec2(0.0);
	float d = 1e20;
	for (int k = 0; k < 3; k++) {
		vec3 e = gP[(k + 1) % 3] - gP[k];
		d = min(d, length(cross(e, gPos - gP[k])) / max(length(e), 1e-9));
	}
	return d < size * (pixels ? gCone : 1.0) * 0.5 ? 1.0 : 0.0;
}

// Light Path node (outputs in order)
float lnx_light_path(int i) {
	bool yes = false;
	switch (i) {
		case 0: yes = (gRayKind & RAY_CAMERA) != 0u; break;
		case 1: yes = (gRayKind & RAY_SHADOW) != 0u; break;
		case 2: yes = (gRayKind & RAY_DIFFUSE) != 0u; break;
		case 3: yes = (gRayKind & RAY_GLOSSY) != 0u; break;
		case 4: yes = (gRayKind & RAY_SINGULAR) != 0u; break;
		case 5: yes = (gRayKind & RAY_REFLECTION) != 0u; break;
		case 6: yes = (gRayKind & RAY_TRANSMISSION) != 0u; break;
		case 7: return gRayT;
		case 8: return float((gRayKind >> 8) & 255u);
		case 9: return float((gRayKind >> 16) & 15u);
		case 10: return float((gRayKind >> 20) & 15u);
		case 11: return float((gRayKind >> 24) & 15u);
		case 12: return float((gRayKind >> 28) & 15u);
	}
	return yes ? 1.0 : 0.0;
}
)GLSL";

	// Between the renderer code and the generated code: samplers are indices
	inline const char* kMaterialDefines = R"GLSL(
#define sampler2D uint
#define texture lnxTexture
#define textureLod lnxTextureLod
#define textureGrad lnxTextureGrad
#define texelFetch lnxTexelFetch
#define textureSize lnxTextureSize
#define u_GraphTex0 gI.Tex[0]
#define u_GraphTex1 gI.Tex[1]
#define u_GraphTex2 gI.Tex[2]
#define u_GraphTex3 gI.Tex[3]
#define u_GraphTex4 gI.Tex[4]
#define u_GraphTex5 gI.Tex[5]
#define u_GraphTex6 gI.Tex[6]
#define u_GraphTex7 gI.Tex[7]
#define u_GraphTex8 gI.Tex[8]
#define u_GraphTex9 gI.Tex[9]
#define u_GraphTex10 gI.Tex[10]
#define u_GraphTex11 gI.Tex[11]
)GLSL";

	// Shader to RGB: direct light (shadow rays) and environment on one surface
	inline const char* kMaterialLight = R"GLSL(
float lnxShadow(vec3 p, vec3 n, vec3 d, float tmax) {
#ifdef STAGE_CHIT
	if (gPass != 2) return 1.0;
	rayQueryEXT q;
	rayQueryInitializeEXT(q, uScene, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, MASK_RADIANCE, offsetRay(p, n), 0.0, d, tmax);
	rayQueryProceedEXT(q);
	return rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;
#else
	return 1.0;
#endif
}
vec3 lnx_light(vec3 albedo, float metallic, float roughness, float specular, vec3 N, float ao) {
	vec3 V = -gRayD, P = gPos;
	roughness = max(roughness, 0.045);
	float a2 = roughness * roughness * roughness * roughness;
	vec3 F0 = mix(vec3(0.08 * specular), albedo, metallic);
	float f90 = clamp(dot(F0, vec3(16.5)), 0.0, 1.0);
	float NdotV = max(dot(N, V), 1e-4);
	vec3 Lo = vec3(0.0);
	for (int i = 0; i < F.Counts.z; i++) {
		Light l = L[i];
		int type = int(l.DirType.w);
		vec3 Ld;
		float att = 1.0, tmax = 1e6;
		if (type == 0) Ld = normalize(-l.DirType.xyz);
		else {
			vec3 d = l.PosRange.xyz - P;
			float dist = length(d), range = max(l.PosRange.w, 1e-3), x = dist / range;
			Ld = d / max(dist, 1e-4);
			if (x >= 1.0) continue;
			float window = clamp(1.0 - x * x * x * x, 0.0, 1.0);
			window *= window;
			if (type == 3) {
				float hx = length(l.DirType.xyz), hy = length(l.Axis.xyz), hz = l.Cone.x;
				float A = 4.0 * (hx * hy + hy * hz + hz * hx) / 1.5;
				att = A / (dist * dist + A / PI) * window;
				tmax = max(dist - max(hx, max(hy, hz)) * 1.8, 0.0);
			}
			else {
				att = window / (dist * dist + 1e-4) / max(range * range * 0.01, 1.0);
				tmax = max(dist - max(l.Axis.w, 1e-3), 0.0);
			}
			if (type == 2) {
				float k = clamp((dot(-Ld, normalize(l.DirType.xyz)) - l.Cone.y) / max(l.Cone.x - l.Cone.y, 1e-4), 0.0, 1.0);
				att *= k * k * (3.0 - 2.0 * k);
			}
		}
		float NdotL = dot(N, Ld);
		if (att <= 0.0 || NdotL <= 0.0) continue;
		vec3 H = normalize(V + Ld);
		float NdotH = max(dot(N, H), 0.0), dn = NdotH * NdotH * (a2 - 1.0) + 1.0;
		float vis = 0.5 / max(NdotL * sqrt(NdotV * NdotV * (1.0 - a2) + a2) + NdotV * sqrt(NdotL * NdotL * (1.0 - a2) + a2), 1e-5);
		vec3 Fs = F0 + (f90 - F0) * pow(1.0 - max(dot(V, H), 0.0), 5.0);
		vec3 f = (1.0 - Fs) * (1.0 - metallic) * albedo / PI + Fs * (a2 / (PI * dn * dn) * vis);
		float s = l.Cone.w > 0.5 ? 1.0 : lnxShadow(P, gFront ? normalize(gNg) : -normalize(gNg), Ld, tmax);
		Lo += f * l.Color.rgb * l.Color.w * att * NdotL * s;
	}
	vec3 Fa = F0 + (max(vec3(1.0 - roughness), F0) * f90 - F0 * f90) * pow(1.0 - NdotV, 5.0);
	vec3 amb = envSky(N, max(F.Env.w - 1.0, 0.0)) * albedo * (1.0 - Fa) * (1.0 - metallic) + envSky(reflect(-V, N), roughness * F.Env.w) * Fa;
	return Lo + amb * F.EnvDist.w * ao;
}
)GLSL";

	// Classic PBR materials (maps + parameters). LnxBSDF of the graph library
	inline const char* kMaterialClassic = R"GLSL(
struct LnxBSDF {
	vec3 BaseColor; float Metallic; float Roughness; float Specular;
	vec3 Emission; vec3 Normal; float AO; float Alpha; vec4 Subsurface;
	float IOR; float Transmission; float Refract; vec3 SpecularTint;
	float Coat; float CoatRoughness; float CoatIOR; vec3 CoatTint;
	float Sheen; float SheenRoughness; vec3 SheenTint;
	float Anisotropy; vec3 Tangent;
	float Translucent; vec3 SubsurfaceRadius; vec3 SubsurfaceAlbedo;
	vec3 VolAbsorption; vec3 VolScatter; vec3 VolEmission; float VolG;
};
vec4 classicTex(int i, vec2 uv) {
	vec2 size = vec2(textureSize(uTextures[nonuniformEXT(gI.Tex[i])], 0));
	return textureLod(uTextures[nonuniformEXT(gI.Tex[i])], uv, max(gLod + 0.5 * log2(size.x * size.y), 0.0));
}
float channelOf(vec4 s, int c) { return c == 0 ? s.r : c == 1 ? s.g : c == 2 ? s.b : s.a; }
LnxBSDF lnx_evaluate_graph() {
	Material m = M[gI.Material];
	vec2 uv = gUV * m.UV.xy + m.UV.zw;
	gLod += 0.5 * log2(max(abs(m.UV.x * m.UV.y), 1e-6));
	LnxBSDF b;
	vec4 albedo = m.Albedo;
	if (m.Maps.x != 0) { vec4 t = classicTex(0, uv); albedo.rgb *= pow(max(t.rgb, vec3(0.0)), vec3(2.2)); albedo.a *= t.a; }
	vec3 N = gNormal;
	if (m.Maps.y != 0) {
		vec3 n = classicTex(1, uv).rgb * 2.0 - 1.0;
		n.xy *= m.Params.z;
		N = normalize(mat3(gTBN[0], gTBN[1], gFront ? gNormal : -gNormal) * normalize(n));
		if (!gFront) N = -N;
	}
	float metallic = m.Params.x, roughness = m.Params.y, ao = 1.0;
	vec4 layered = m.Maps2.z != 0 ? classicTex(6, uv) : vec4(0.0);
	if (m.Maps2.z != 0 && (m.Maps2.w & 1) != 0) metallic = channelOf(layered, (m.Maps2.w >> 4) & 3) * m.Subsurface.w;
	else if (m.Maps.z != 0) metallic = classicTex(2, uv).r * m.Subsurface.w;
	if (m.Maps2.z != 0 && (m.Maps2.w & 2) != 0) roughness = channelOf(layered, (m.Maps2.w >> 6) & 3) * m.Emission.w;
	else if (m.Maps.w != 0) roughness = classicTex(3, uv).r * m.Emission.w;
	if (m.Maps2.z != 0 && (m.Maps2.w & 4) != 0) ao = channelOf(layered, (m.Maps2.w >> 8) & 3);
	else if (m.Maps2.x != 0) ao = classicTex(4, uv).r;
	vec3 emission = m.Emission.rgb;
	if (m.Maps2.y != 0) emission *= pow(max(classicTex(5, uv).rgb, vec3(0.0)), vec3(2.2));
	b.BaseColor = albedo.rgb; b.Alpha = albedo.a; b.Metallic = clamp(metallic, 0.0, 1.0); b.Roughness = clamp(roughness, 0.0, 1.0);
	b.Specular = m.Params.w; b.Emission = emission; b.Normal = N; b.AO = ao; b.Subsurface = vec4(m.Subsurface.rgb, m.Extra.x);
	b.IOR = 1.5; b.Transmission = 0.0; b.Refract = 1.0; b.SpecularTint = vec3(1.0);
	b.Coat = 0.0; b.CoatRoughness = 0.03; b.CoatIOR = 1.5; b.CoatTint = vec3(1.0);
	b.Sheen = 0.0; b.SheenRoughness = 0.5; b.SheenTint = vec3(1.0);
	b.Anisotropy = 0.0; b.Tangent = vec3(1.0, 0.0, 0.0);
	b.Translucent = 0.0; b.SubsurfaceRadius = max(m.Subsurface.rgb, vec3(0.02)) * 0.05; b.SubsurfaceAlbedo = albedo.rgb;
	b.VolAbsorption = vec3(0.0); b.VolScatter = vec3(0.0); b.VolEmission = vec3(0.0); b.VolG = 0.0;
	return b;
}
)GLSL";

	inline const char* kMaterialMain = R"GLSL(
#undef dFdx
#undef dFdy
#undef fwidth
float finite(float v) { return isnan(v) || isinf(v) ? 0.0 : v; }
vec3 finite(vec3 v) { return vec3(finite(v.x), finite(v.y), finite(v.z)); }

void lnxBegin(int inst, int prim, vec2 bary, vec3 o, vec3 d, float t, uint kind, float cone) {
	gRayO = o; gRayD = d; gRayT = t; gRayKind = kind; gCone = cone;
	lnxSetup(inst, prim);
	gFront = dot(gNg, d) < 0.0;
#if !defined(STAGE_CHIT) && !defined(STAGE_AHIT)
	gFragCoord = vec4((vec2(gl_LaunchIDEXT.xy) + 0.5) / F.Jitter.w, 0.5, 1.0);
#else
	gFragCoord = vec4((vec2(payload.bary & 0xFFFFu, payload.bary >> 16) + 0.5) / F.Jitter.w, 0.5, 1.0);
#endif
	lnxInterpolate(bary);
}

#if defined(STAGE_CHIT)
void main() {
#ifdef PT_CLOCK
	uint t0 = TNOW();
#endif
	float cone = uintBitsToFloat(payload.d[1]) + uintBitsToFloat(payload.d[2]) * gl_HitTEXT;
	gSeed = payload.d[3];
	lnxBegin(gl_InstanceCustomIndexEXT, gl_PrimitiveID, attribs, gl_WorldRayOriginEXT, gl_WorldRayDirectionEXT, gl_HitTEXT, payload.d[0], cone);
	vec2 dx, dy;
	lnxFootprint(dx, dy);
#ifdef DERIVATIVES
	float lod = gLod;
	gPass = 0; gSlot = 0; lnxInterpolate(attribs + dx); lnx_evaluate_graph();
	gPass = 1; gSlot = 0; gLod = lod; lnxInterpolate(attribs + dy); lnx_evaluate_graph();
	gPass = 2; gSlot = 0; gLod = lod; lnxInterpolate(attribs);
#endif
	LnxBSDF b = lnx_evaluate_graph();
	vec3 Ng = normalize(gFront ? gNg : -gNg);
	vec3 N = finite(b.Normal);
	N = dot(N, N) > 1e-8 ? normalize(N) : gNormal;
	// (without anisotropy any tangent will do: the vertices do not have to load theirs)
	vec3 tangent = b.Anisotropy > 0.0 ? finite(b.Tangent) : vec3(1.0, 0.0, 0.0);
	tangent = dot(tangent, tangent) > 1e-8 ? normalize(tangent) : vec3(1.0, 0.0, 0.0);
	vec3 base = max(finite(b.BaseColor), vec3(0.0)), emission = clamp(finite(b.Emission), vec3(0.0), vec3(60000.0));
	payload.t = gl_HitTEXT;
	payload.inst = gl_InstanceCustomIndexEXT;
	payload.prim = gl_PrimitiveID;
	payload.bary = packUnorm2x16(attribs);
	payload.d[0] = packHalf2x16(base.rg);
	payload.d[1] = packHalf2x16(vec2(base.b, clamp(b.Metallic, 0.0, 1.0)));
	payload.d[2] = packHalf2x16(vec2(clamp(b.Roughness, 0.0, 1.0), max(b.Specular, 0.0)));
	payload.d[3] = packHalf2x16(emission.rg);
	payload.d[4] = packHalf2x16(vec2(emission.b, gFront ? 1.0 : 0.0));
	payload.d[5] = packHalf2x16(b.SpecularTint.rg);
	payload.d[6] = packHalf2x16(vec2(b.SpecularTint.b, clamp(b.Anisotropy, 0.0, 1.0)));
	payload.d[7] = packHalf2x16(b.SubsurfaceAlbedo.rg);
	payload.d[8] = packHalf2x16(vec2(b.SubsurfaceAlbedo.b, clamp(b.Subsurface.a, 0.0, 1.0)));
	payload.d[9] = packHalf2x16(b.SubsurfaceRadius.rg);
	payload.d[10] = packHalf2x16(vec2(b.SubsurfaceRadius.b, clamp(b.Translucent, 0.0, 1.0)));
	payload.d[11] = packHalf2x16(vec2(max(b.IOR, 1.0), clamp(b.Transmission, 0.0, 1.0)));
	payload.d[12] = packHalf2x16(vec2(b.Refract, clamp(b.Coat, 0.0, 1.0)));
	payload.d[13] = packHalf2x16(vec2(b.CoatRoughness, b.CoatIOR));
	payload.d[14] = packUnorm4x8(vec4(clamp(b.CoatTint, 0.0, 1.0), clamp(b.Sheen, 0.0, 1.0)));
	payload.d[15] = packHalf2x16(vec2(b.SheenRoughness, b.SheenTint.r));
	payload.d[16] = packHalf2x16(b.SheenTint.gb);
	payload.d[17] = packDir(N);
	payload.d[18] = packDir(Ng);
	payload.d[19] = packDir(tangent);
	payload.d[20] = packHalf2x16(b.VolAbsorption.rg);
	payload.d[21] = packHalf2x16(vec2(b.VolAbsorption.b, b.VolScatter.r));
	payload.d[22] = packHalf2x16(b.VolScatter.gb);
	payload.d[23] = packHalf2x16(b.VolEmission.rg);
	payload.d[24] = packHalf2x16(vec2(b.VolEmission.b, b.VolG));
	payload.d[25] = packDir(gNormal);
#ifdef PT_CLOCK
	payload.d[26] = TNOW() - t0;
#endif
}
#elif defined(STAGE_AHIT)
void main() {
	gSeed = hashCombine(payload.d[3], uint(gl_PrimitiveID) * 31u + floatBitsToUint(gl_HitTEXT));
	gPass = 1;
	lnxBegin(gl_InstanceCustomIndexEXT, gl_PrimitiveID, attribs, gl_WorldRayOriginEXT, gl_WorldRayDirectionEXT, gl_HitTEXT, payload.d[0],
		uintBitsToFloat(payload.d[1]) + uintBitsToFloat(payload.d[2]) * gl_HitTEXT);
	vec2 dx, dy;
	lnxFootprint(dx, dy);
	LnxBSDF b = lnx_evaluate_graph();
#ifdef BLENDED
	if (b.Alpha < 0.999 && gRandom() >= b.Alpha) ignoreIntersectionEXT;
#else
	if (b.Alpha < 0.5) ignoreIntersectionEXT;
#endif
}
#elif defined(STAGE_SHADOW)
void main() {
#ifdef PT_CLOCK
	uint t0 = TNOW();
#endif
	gSeed = hashCombine(shadow.seed, uint(gl_PrimitiveID));
	gPass = 1;
	lnxBegin(gl_InstanceCustomIndexEXT, gl_PrimitiveID, attribs, gl_WorldRayOriginEXT, gl_WorldRayDirectionEXT, gl_HitTEXT, RAY_SHADOW, 0.002 * gl_HitTEXT);
	vec2 dx, dy;
	lnxFootprint(dx, dy);
	LnxBSDF b = lnx_evaluate_graph();
	float alpha = clamp(b.Alpha, 0.0, 1.0);
#ifndef BLENDED
	alpha = alpha < 0.5 ? 0.0 : 1.0;
#endif
	float trans = clamp(b.Transmission, 0.0, 1.0) * (1.0 - clamp(b.Metallic, 0.0, 1.0));
	// Glass: tinted shadow without refraction. (Off: only straight-through surfaces let light pass)
	if (b.Refract > 0.5) {
		// (its caustics arrive as photons)
		if ((F.Quality.z & FLAG_TINTED_SHADOWS) == 0 || gI.Pad > 1.5) trans = 0.0;
		float f0 = min(0.08 * max(b.Specular, 0.0), 1.0);
		trans *= 1.0 - (f0 + (1.0 - f0) * pow(1.0 - min(abs(dot(normalize(b.Normal), gRayD)), 1.0), 5.0));
	}
	shadow.T *= mix(vec3(1.0), clamp(b.BaseColor, 0.0, 1.0) * trans, alpha);
#ifdef PT_CLOCK
	shadow.ticks += TNOW() - t0;
#endif
	if (max3(shadow.T) > 0.004) ignoreIntersectionEXT;
}
#elif defined(STAGE_CALL)
void main() {
	gSeed = 1u;
	gPass = 1;
	vec3 w = vec3(1.0 - query.bary.x - query.bary.y, query.bary);
	gCone = query.cone; gRayKind = RAY_DIFFUSE; gRayO = query.from;
	lnxSetup(query.inst, query.prim);
	vec3 p = gP[0] * w.x + gP[1] * w.y + gP[2] * w.z;
	gRayT = distance(p, query.from);
	gRayD = (p - query.from) / max(gRayT, 1e-6);
	gFront = dot(gNg, gRayD) < 0.0;
	gFragCoord = vec4(0.5);
	lnxInterpolate(query.bary);
	vec2 dx, dy;
	lnxFootprint(dx, dy);
	LnxBSDF b = lnx_evaluate_graph();
	query.value = clamp(finite(b.Emission), vec3(0.0), vec3(60000.0));
	query.from = vec3(b.Alpha);
}
#endif
)GLSL";

	inline const char* kMiss = R"GLSL(
layout(location = 0) rayPayloadInEXT HitPayload payload;
void main() { payload.t = -1.0; }
)GLSL";
	inline const char* kShadowMiss = R"GLSL(
layout(location = 1) rayPayloadInEXT ShadowPayload shadow;
void main() { shadow.hit = 0; }
)GLSL";

	// ============================================================================
	// RADIANCE CACHE
	// ============================================================================

	// World space hash grid with the light that leaves rough surfaces (without their emission).
	// Sparse paths feed it, every path of the image may end in it
	inline const char* kCache = R"GLSL(
layout(set = 0, binding = 11, scalar) buffer CacheKeyB { uint CK[]; };
layout(set = 0, binding = 12, scalar) buffer CacheAccB { uint CA[]; };     // r, g, b (fixed point), samples of this frame
layout(set = 0, binding = 13, std430) buffer CacheDataB { uvec4 CD[]; };   // rg, b + fast luminance (half floats), samples, age
const uint CACHE_MASK = (1u << 20) - 1u, CACHE_PROBES = 8u, CACHE_NONE = 0xFFFFFFFFu;
const float CACHE_SCALE = 2048.0;
float cacheVoxel(vec3 P, out int level) {
	float s = max(distance(P, F.CamPos.xyz) * F.Cache.x, F.Cache.y);
	level = int(ceil(log2(s / F.Cache.y)));
	return F.Cache.y * exp2(float(level));
}
// The normal picks one of six sides: the two faces of a thin wall do not mix
void cacheHash(vec3 P, vec3 N, out uint slot, out uint key) {
	int level;
	float size = cacheVoxel(P, level);
	// A little above the surface: flat walls that lie on a voxel border do not flicker between two
	ivec3 c = ivec3(floor((P + N * size * 0.05) / size));
	vec3 a = abs(N);
	int side = a.x >= a.y && a.x >= a.z ? (N.x > 0.0 ? 0 : 1) : a.y >= a.z ? (N.y > 0.0 ? 2 : 3) : (N.z > 0.0 ? 4 : 5);
	uint h = hashU(uint(c.x) + 0x9E3779B9u);
	h = hashU(h ^ (uint(c.y) * 0x85EBCA6Bu));
	h = hashU(h ^ (uint(c.z) * 0xC2B2AE35u));
	h = hashU(h ^ uint(level * 8 + side));
	slot = h & CACHE_MASK;
	key = hashU(h ^ (uint(c.x) * 73856093u) ^ (uint(c.y) * 19349663u) ^ (uint(c.z) * 83492791u)) | 1u;
}
uint cacheFind(vec3 P, vec3 N) {
	uint slot, key;
	cacheHash(P, N, slot, key);
	for (uint i = 0u; i < CACHE_PROBES; i++) { uint e = (slot + i) & CACHE_MASK; if (CK[e] == key) return e; }
	return CACHE_NONE;
}
bool cacheGet(vec3 P, vec3 N, out vec3 L) {
	L = vec3(0.0);
	uint e = cacheFind(P, N);
	if (e == CACHE_NONE) return false;
	uvec4 d = CD[e];
	if (float(d.z) < F.Cache.z) return false;
	vec2 bf = unpackHalf2x16(d.y);
	L = vec3(unpackHalf2x16(d.x), bf.x);
	return true;
}
)GLSL";

	inline const char* kCacheWrite = R"GLSL(
uint cacheInsert(vec3 P, vec3 N) {
	uint slot, key;
	cacheHash(P, N, slot, key);
	uint found = cacheFind(P, N);
	if (found != CACHE_NONE) return found;
	for (uint i = 0u; i < CACHE_PROBES; i++) {
		uint e = (slot + i) & CACHE_MASK;
		uint before = atomicCompSwap(CK[e], 0u, key);
		if (before == 0u || before == key) return e;
	}
	return CACHE_NONE;
}
void cacheAdd(uint e, vec3 L, vec4 u) {
	// Stochastic rounding: dim light is not lost
	uvec3 v = uvec3(floor(min(L, vec3(64.0)) * CACHE_SCALE + u.xyz));
	if (v.x > 0u) atomicAdd(CA[e * 4u], v.x);
	if (v.y > 0u) atomicAdd(CA[e * 4u + 1u], v.y);
	if (v.z > 0u) atomicAdd(CA[e * 4u + 2u], v.z);
	atomicAdd(CA[e * 4u + 3u], 1u);
}
)GLSL";

	// Samples of the frame into the entries
	inline const char* kCacheResolve = R"GLSL(
layout(local_size_x = 256) in;
void main() {
	uint e = gl_GlobalInvocationID.x;
	uint key = CK[e];
	if (key == 0u) return;
	uint c = CA[e * 4u + 3u];
	uvec4 d = CD[e];
	if (c > 0u) {
		vec3 now = vec3(CA[e * 4u], CA[e * 4u + 1u], CA[e * 4u + 2u]) / (CACHE_SCALE * float(c));
		vec2 bf = unpackHalf2x16(d.y);
		vec3 L = vec3(unpackHalf2x16(d.x), bf.x);
		float n = float(d.z), fast = bf.y;
		// The light changed: shorter history
		fast = n > 0.0 ? mix(fast, luma(now), min(float(c) / 24.0, 0.5)) : luma(now);
		float slow = luma(L);
		if (n > 32.0 && abs(fast - slow) > 0.2 * max(fast, slow) + 0.01) n = min(n, 24.0);
		n = min(n + float(c), F.Cache.w);
		L = mix(L, now, min(float(c) / n, 1.0));
		CD[e] = uvec4(packHalf2x16(L.rg), packHalf2x16(vec2(L.b, fast)), uint(n), 0u);
		CA[e * 4u] = 0u; CA[e * 4u + 1u] = 0u; CA[e * 4u + 2u] = 0u; CA[e * 4u + 3u] = 0u;
	}
	else {
		d.w++;
		if (d.w > 90u) { CK[e] = 0u; d = uvec4(0u); }
		CD[e] = d;
	}
}
)GLSL";

	// ============================================================================
	// LIGHT TRANSPORT
	// ============================================================================

	inline const char* kBsdf = R"GLSL(
#ifndef NO_TRACE
layout(location = 0) rayPayloadEXT HitPayload payload;
layout(location = 1) rayPayloadEXT ShadowPayload shadow;
layout(location = 2) callableDataEXT EmissionQuery query;
#endif
uvec2 gPx = uvec2(0u);   // pixel of the path
#if defined(PT_COUNT) || defined(PT_CLOCK)
layout(set = 0, binding = 10, scalar) buffer CounterB { uint Cnt[128]; };
#endif
#ifdef PT_CLOCK
// 0 all, 1 rays (their materials too), 2 materials of those, 3 shadow rays, 4 materials of those, 5 choice of lights, 6 BSDF, 7 subsurface, 8 volumes, 9 cache, 10 caustics, 11 emission of textured lights, 12 how many
uint gTk[16] = uint[](0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
#define TADD(i, t) gTk[i] += TNOW() - (t)
void tickFlush(int base, uint seed) {
	uint k = seed * 2654435769u;
	for (int i = 0; i < 12; i++) { k = k * 747796405u + 2891336453u; if (gTk[i] != 0u) atomicAdd(Cnt[base + i], (gTk[i] + (k >> 22)) >> 10); }
	atomicAdd(Cnt[base + 12], 1u);
	if (gTk[13] != 0u) atomicAdd(Cnt[base + 13], gTk[13]);   // rays
	if (gTk[14] != 0u) atomicAdd(Cnt[base + 14], gTk[14]);   // ended in the cache
}
#else
#define TADD(i, t)
#endif
#ifdef PT_COUNT
uint cRadiance = 0u, cShadow = 0u, cSss = 0u, cCall = 0u, cBounce = 0u, cSaved = 0u;
#define COUNT(x) x++
#else
#define COUNT(x)
#endif

// ---- Random numbers: Owen scrambled Sobol, 4 dimensions at a time (Burley 2020) ----
// (the points of every byte of the index, for dimensions 2, 3 and 4: see SobolTable)
// ahead of the tables of the sky
uint gPixelSeed, gIndex, gDim;
uint laineKarras(uint x, uint seed) { x += seed; x ^= x * 0x6c50b47cu; x ^= x * 0xb82f1e52u; x ^= x * 0xc7afe638u; x ^= x * 0x8d22f6e6u; return x; }
uint owen(uint x, uint seed) { return bitfieldReverse(laineKarras(bitfieldReverse(x), seed)); }
vec4 rnd4() {
	uint seed = hashU(gPixelSeed + gDim * 0x9e3779b9u);
	gDim++;
	uint idx = owen(gIndex, seed) & 0xFFFFu;
	uint lowB = (idx & 255u) * 3u, highB = 768u + (idx >> 8) * 3u;
	uvec4 x = uvec4(bitfieldReverse(idx), floatBitsToUint(vec3(EnvCdf[lowB], EnvCdf[lowB + 1u], EnvCdf[lowB + 2u])) ^ floatBitsToUint(vec3(EnvCdf[highB], EnvCdf[highB + 1u], EnvCdf[highB + 2u])));
	x = uvec4(owen(x.x, hashU(seed ^ 0x1u)), owen(x.y, hashU(seed ^ 0x2u)), owen(x.z, hashU(seed ^ 0x3u)), owen(x.w, hashU(seed ^ 0x4u)));
	return vec4(x >> 8) / 16777216.0;
}

// ---- Surface ----
struct Surf {
	vec3 P, Ng, N, V, T, B;
	vec3 base, diffuse; float metallic, rough, ax, ay; bool mirror;
	vec3 F0; float f90;
	float trans, ior, specScale; bool refr, front;
	float sssWeight; vec3 sssAlbedo, sssRadius; float translucent;
	float coat, coatA, coatF0; vec3 coatTint;
	float sheen, sheenRough; vec3 sheenTint;
	vec3 emission;
	vec3 volA, volS, volE; float volG;
	float pD, pS, pT, pC, pH, pL, pX;   // lobe probabilities: diffuse, specular, transmission, coat, sheen, translucent, subsurface
	int inst, prim;
};
float pow5(float x) { float x2 = x * x; return x2 * x2 * x; }
vec3 schlick(vec3 f0, float f90, float c) { return f0 + (f90 - f0) * pow5(clamp(1.0 - c, 0.0, 1.0)); }
// Unpolarized dielectric; eta = transmitted / incident
float fresnelDielectric(float c, float eta) {
	float s2 = (1.0 - c * c) / (eta * eta);
	if (s2 >= 1.0) return 1.0;
	float ct = sqrt(1.0 - s2);
	float a = (c - eta * ct) / (c + eta * ct), b = (eta * c - ct) / (eta * c + ct);
	return 0.5 * (a * a + b * b);
}
vec3 envBRDF(vec3 F0, float f90, float roughness, float NdotV) {
	vec4 r = roughness * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
	float a004 = min(r.x * r.x, exp2(-9.28 * NdotV)) * r.x + r.y;
	vec2 ab = vec2(-1.04, 1.04) * a004 + r.zw;
	return max(F0 * ab.x + f90 * ab.y, vec3(0.0));
}
float etaOf(Surf s) { return s.front ? s.ior : 1.0 / s.ior; }
// Reflected share of the specular lobe (dielectric interface for what is transmissive)
vec3 specularF(Surf s, float c) {
	vec3 f = schlick(s.F0, s.f90, c);
	if (s.trans > 0.0 && s.refr) {
		float eta = etaOf(s);
		float d = fresnelDielectric(c, eta);
		f = mix(f, vec3(d >= 1.0 ? 1.0 : d * s.specScale), s.trans);
	}
	return f;
}

Surf unpackSurface(HitPayload p, vec3 o, vec3 d) {
	Surf s;
	vec2 h;
	s.V = -d;
	s.P = o + d * p.t;
	s.inst = p.inst; s.prim = p.prim;
	h = unpackHalf2x16(p.d[1]); s.base = vec3(unpackHalf2x16(p.d[0]), h.x); s.metallic = h.y;
	h = unpackHalf2x16(p.d[2]); s.rough = h.x; float specular = h.y;
	h = unpackHalf2x16(p.d[4]); s.emission = vec3(unpackHalf2x16(p.d[3]), h.x); s.front = h.y > 0.5;
	h = unpackHalf2x16(p.d[6]); vec3 specTint = vec3(unpackHalf2x16(p.d[5]), h.x); float aniso = h.y;
	h = unpackHalf2x16(p.d[8]); s.sssAlbedo = vec3(unpackHalf2x16(p.d[7]), h.x); s.sssWeight = h.y;
	h = unpackHalf2x16(p.d[10]); s.sssRadius = vec3(unpackHalf2x16(p.d[9]), h.x); s.translucent = h.y;
	h = unpackHalf2x16(p.d[11]); s.ior = max(h.x, 1.0); s.trans = h.y * (1.0 - s.metallic);
	h = unpackHalf2x16(p.d[12]); s.refr = h.x > 0.5; s.coat = h.y;
	h = unpackHalf2x16(p.d[13]); float cr = clamp(h.x, 0.03, 1.0); s.coatA = cr * cr; s.coatF0 = (h.y - 1.0) / (h.y + 1.0); s.coatF0 *= s.coatF0;
	vec4 c = unpackUnorm4x8(p.d[14]); s.coatTint = c.rgb; s.sheen = c.a;
	h = unpackHalf2x16(p.d[15]); s.sheenRough = h.x; s.sheenTint = vec3(h.y, unpackHalf2x16(p.d[16]));
	s.N = unpackDir(p.d[17]); s.Ng = unpackDir(p.d[18]); s.T = unpackDir(p.d[19]);
	h = unpackHalf2x16(p.d[21]); s.volA = vec3(unpackHalf2x16(p.d[20]), h.x); s.volS = vec3(h.y, unpackHalf2x16(p.d[22]));
	h = unpackHalf2x16(p.d[24]); s.volE = vec3(unpackHalf2x16(p.d[23]), h.x); s.volG = h.y;

	// Shading normals that look away from the viewer are bent back
	float nv = dot(s.N, s.V);
	if (nv < 0.02) s.N = normalize(s.N + s.V * (0.02 - nv));
	s.T = s.T - s.N * dot(s.N, s.T);
	s.T = dot(s.T, s.T) > 1e-4 ? normalize(s.T) : vec3(0.0);
	if (dot(s.T, s.T) < 0.5) basis(s.N, s.T, s.B);
	s.B = cross(s.N, s.T);

	s.mirror = s.rough < 0.045;
	float r = max(s.rough, 0.045);
	float a = r * r, aspect = sqrt(1.0 - 0.9 * aniso);
	s.ax = max(a / aspect, 0.002);
	s.ay = max(a * aspect, 0.002);
	s.F0 = mix(min(vec3(0.08 * specular) * specTint, vec3(1.0)), s.base, s.metallic);
	s.f90 = clamp(dot(s.F0, vec3(16.5)), 0.0, 1.0);
	float f0ior = (s.ior - 1.0) / (s.ior + 1.0);
	f0ior *= f0ior;
	s.specScale = f0ior > 1e-5 ? clamp(0.08 * specular / f0ior, 0.0, 1.0) : 0.0;
	s.diffuse = s.base * (1.0 - s.metallic) * (1.0 - s.trans);
	return s;
}

void lobeProbabilities(inout Surf s) {
	float nv = clamp(dot(s.N, s.V), 0.0, 1.0);
	float fs = luma(specularF(s, nv));
	if (!s.mirror) fs = max(fs, luma(envBRDF(s.F0, s.f90, s.rough, nv)) * (1.0 - s.trans));
	float fc = s.coat * (s.coatF0 + (1.0 - s.coatF0) * pow5(1.0 - nv));
	float under = 1.0 - fc;
	float diff = luma(s.diffuse) * (1.0 - min(luma(schlick(s.F0, s.f90, nv)), 1.0));
	s.pS = fs * under;
	s.pC = fc;
	s.pD = diff * (1.0 - s.translucent) * (1.0 - s.sssWeight) * under;
	s.pX = max(diff, luma(s.sssAlbedo) * (1.0 - s.metallic) * (1.0 - s.trans)) * (1.0 - s.translucent) * s.sssWeight * under;
	s.pL = diff * s.translucent * under;
	s.pT = s.trans * max(luma(s.base), 0.05) * max(1.0 - fs, 0.0) * under;
	s.pH = s.sheen * luma(s.sheenTint) * 0.35;
	float sum = s.pS + s.pC + s.pD + s.pX + s.pL + s.pT + s.pH;
	if (sum <= 1e-6) { s.pD = 1.0; return; }
	float k = 1.0 / sum;
	s.pS *= k; s.pC *= k; s.pD *= k; s.pX *= k; s.pL *= k; s.pT *= k; s.pH *= k;
}

float ggxD(float th, float bh, float nh, float ax, float ay) {
	float f = th * th / (ax * ax) + bh * bh / (ay * ay) + nh * nh;
	return 1.0 / (PI * ax * ay * f * f);
}
float smithL(float tv, float bv, float nv, float ax, float ay) {   // lambda
	return 0.5 * (sqrt(1.0 + (ax * ax * tv * tv + ay * ay * bv * bv) / max(nv * nv, 1e-12)) - 1.0);
}
vec3 sampleVNDF(vec3 Ve, float ax, float ay, vec2 u) {
	vec3 Vh = normalize(vec3(ax * Ve.x, ay * Ve.y, Ve.z));
	float phi = 2.0 * PI * u.x;
	float z = (1.0 - u.y) * (1.0 + Vh.z) - Vh.z;
	float st = sqrt(clamp(1.0 - z * z, 0.0, 1.0));
	vec3 h = vec3(st * cos(phi), st * sin(phi), z) + Vh;
	return normalize(vec3(ax * h.x, ay * h.y, max(h.z, 0.0)));
}
vec3 cosineSample(vec3 n, vec2 u) {
	vec3 t, b;
	basis(n, t, b);
	float r = sqrt(u.x), a = 2.0 * PI * u.y;
	return normalize(t * (r * cos(a)) + b * (r * sin(a)) + n * sqrt(max(1.0 - u.x, 1e-6)));
}
float charlieD(float r, float nh) { float inv = 1.0 / max(r, 0.05); return (2.0 + inv) * pow(max(1.0 - nh * nh, 0.0), inv * 0.5) / (2.0 * PI); }

struct Eval { vec3 diff; vec3 spec; float pdf; };
// BSDF x cosine for light coming from L (subsurface and refraction apart). `punctual`: lights without
// size, also seen by mirrors (as a small highlight, like in the raster engine)
Eval evalBsdf(Surf s, vec3 L, bool punctual) {
	Eval e = Eval(vec3(0.0), vec3(0.0), 0.0);
	float nl = dot(s.N, L), nv = max(dot(s.N, s.V), 1e-4);
	if (nl <= 0.0 || dot(s.Ng, L) <= 0.0) {
		// Light from behind: translucent
		if (s.translucent > 0.0 && dot(s.Ng, L) < 0.0) {
			float c = max(-nl, 0.0);
			e.diff = s.diffuse * s.translucent * c / PI;
			e.pdf = s.pL * c / PI;
		}
		return e;
	}
	vec3 H = normalize(s.V + L);
	float nh = max(dot(s.N, H), 0.0), vh = max(dot(s.V, H), 1e-4);
	vec3 Fs = specularF(s, vh);
	vec3 base = (1.0 - schlick(s.F0, s.f90, vh)) * s.diffuse * ((1.0 - s.translucent) * (1.0 - s.sssWeight) / PI);
	vec3 spec = vec3(0.0);
	e.pdf = s.pD * nl / PI;
	if (!s.mirror || punctual) {
		float th = dot(s.T, H), bh = dot(s.B, H);
		float D = ggxD(th, bh, nh, s.ax, s.ay);
		float lv = smithL(dot(s.T, s.V), dot(s.B, s.V), nv, s.ax, s.ay), ll = smithL(dot(s.T, L), dot(s.B, L), nl, s.ax, s.ay);
		spec = Fs * (D / (4.0 * nv * nl * (1.0 + lv + ll)));
		if (!s.mirror) e.pdf += s.pS * D / (4.0 * nv * (1.0 + lv));
	}
	if (s.sheen > 0.0) {
		spec += s.sheen * s.sheenTint * (charlieD(s.sheenRough, nh) / (4.0 * (nl + nv - nl * nv) + 1e-4));
		e.pdf += s.pH * nl / PI;
	}
	if (s.coat > 0.0) {
		float Fc = s.coat * (s.coatF0 + (1.0 - s.coatF0) * pow5(1.0 - vh));
		float D = ggxD(dot(s.T, H), dot(s.B, H), nh, s.coatA, s.coatA);
		float lv = smithL(dot(s.T, s.V), dot(s.B, s.V), nv, s.coatA, s.coatA), ll = smithL(dot(s.T, L), dot(s.B, L), nl, s.coatA, s.coatA);
		base *= s.coatTint * (1.0 - Fc);
		spec = spec * s.coatTint * (1.0 - Fc) + vec3(Fc * D / (4.0 * nv * nl * (1.0 + lv + ll)));
		e.pdf += s.pC * D / (4.0 * nv * (1.0 + lv));
	}
	e.diff = base * nl;
	e.spec = spec * nl;
	return e;
}

const int LOBE_DIFFUSE = 0, LOBE_SPECULAR = 1, LOBE_TRANSMIT = 2, LOBE_STRAIGHT = 3, LOBE_TRANSLUCENT = 4, LOBE_SUBSURFACE = 5;
struct Sample { vec3 L; vec3 weight; float pdf; int lobe; bool delta; bool ok; float spec; };   // spec: specular share of the weight

Sample sampleBsdf(Surf s, vec4 u) {
	Sample r = Sample(vec3(0.0), vec3(0.0), 0.0, LOBE_DIFFUSE, false, false, 1.0);
	float x = u.x;
	vec3 Ve = vec3(dot(s.T, s.V), dot(s.B, s.V), max(dot(s.N, s.V), 1e-4));
	float coatKeep = 1.0;
	if (s.coat > 0.0) coatKeep = 1.0 - s.coat * (s.coatF0 + (1.0 - s.coatF0) * pow5(1.0 - Ve.z));
	if (x < s.pX) { r.lobe = LOBE_SUBSURFACE; r.weight = vec3(coatKeep / s.pX); r.ok = true; return r; }
	x -= s.pX;
	if (x < s.pT) {
		// Transmission
		vec3 keep = s.base * (s.trans * coatKeep / s.pT);
		if (s.coat > 0.0) keep *= s.coatTint;
		if (!s.refr) {
			// Straight through (Transparent BSDF, thin surfaces), blurred by the roughness
			vec3 f = 1.0 - schlick(s.F0, s.f90, Ve.z);
			r.ok = true;
			r.weight = keep * f;
			r.L = -s.V;
			r.delta = true;
			r.lobe = LOBE_STRAIGHT;
			if (!s.mirror && s.rough > 0.05) {
				vec3 h = sampleVNDF(Ve, s.ax, s.ay, u.yz);
				vec3 l = reflect(-Ve, h);
				if (l.z <= 0.0) { r.ok = false; return r; }
				r.L = normalize(s.T * l.x + s.B * l.y - s.N * l.z);
				r.delta = false;
				r.lobe = LOBE_TRANSMIT;
				r.ok = dot(r.L, s.Ng) < 0.0;
			}
			return r;
		}
		float eta = etaOf(s);
		vec3 h = s.mirror ? vec3(0.0, 0.0, 1.0) : sampleVNDF(Ve, s.ax, s.ay, u.yz);
		float c = dot(Ve, h);
		vec3 l = refract(-Ve, h, 1.0 / eta);
		float F = fresnelDielectric(abs(c), eta);
		if (dot(l, l) < 0.5 || l.z >= 0.0 || F >= 1.0) return r;   // total reflection: the specular lobe takes it
		float g = s.mirror ? 1.0 : 1.0 / (1.0 + smithL(l.x, l.y, abs(l.z), s.ax, s.ay) / (1.0 + smithL(Ve.x, Ve.y, Ve.z, s.ax, s.ay)));
		r.L = normalize(s.T * l.x + s.B * l.y + s.N * l.z);
		r.weight = keep * ((1.0 - F * s.specScale) * g);
		r.delta = s.mirror;
		r.lobe = LOBE_TRANSMIT;
		r.ok = dot(r.L, s.Ng) < 0.0;
		return r;
	}
	x -= s.pT;
	if (x < s.pL) {
		r.lobe = LOBE_TRANSLUCENT;
		r.L = cosineSample(-s.N, u.yz);
		if (dot(r.L, s.Ng) >= 0.0) return r;
	}
	else if (x - s.pL < s.pS) {
		r.lobe = LOBE_SPECULAR;
		if (s.mirror) {
			r.L = reflect(-s.V, s.N);
			r.delta = true;
			r.weight = specularF(s, Ve.z) * (coatKeep / s.pS);
			if (s.coat > 0.0) r.weight *= s.coatTint;
			r.ok = dot(r.L, s.Ng) > 0.0;
			return r;
		}
		vec3 l = reflect(-Ve, sampleVNDF(Ve, s.ax, s.ay, u.yz));
		r.L = normalize(s.T * l.x + s.B * l.y + s.N * l.z);
	}
	else if (x - s.pL - s.pS < s.pC) {
		r.lobe = LOBE_SPECULAR;
		vec3 l = reflect(-Ve, sampleVNDF(Ve, s.coatA, s.coatA, u.yz));
		r.L = normalize(s.T * l.x + s.B * l.y + s.N * l.z);
	}
	else {
		r.lobe = LOBE_DIFFUSE;
		r.L = cosineSample(s.N, u.yz);
	}
	Eval e = evalBsdf(s, r.L, false);
	if (e.pdf <= 1e-9) return r;
	r.pdf = e.pdf;
	r.weight = (e.diff + e.spec) / e.pdf;
	r.spec = luma(e.spec) / max(luma(e.diff + e.spec), 1e-9);
	r.ok = true;
	return r;
}
)GLSL";

	inline const char* kLights = R"GLSL(
// ---- Shadow ray: how much light arrives (colored by glass) ----
#ifndef NO_TRACE
vec3 visibility(vec3 p, vec3 ng, vec3 d, float tmax) {
	shadow.T = vec3(1.0);
	shadow.hit = 1;
	shadow.seed = hashCombine(gPixelSeed, gDim + gIndex * 64u);
#ifdef PT_CLOCK
	shadow.ticks = 0u;
#endif
	vec3 o = offsetRay(p, dot(ng, d) >= 0.0 ? ng : -ng);
	COUNT(cShadow);
#ifndef NO_INLINE_SHADOWS
	// Inline first: only what is not opaque (glass, alpha) needs the material shaders. A trace call
	// saves and restores the whole state of the path
	{
		rayQueryEXT q;
		rayQueryInitializeEXT(q, uScene, gl_RayFlagsTerminateOnFirstHitEXT, MASK_SHADOW, o, 0.0, d, tmax);
		bool colored = false;
		while (rayQueryProceedEXT(q)) colored = true;
		if (rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionNoneEXT) return vec3(0.0);
		if (!colored) return vec3(1.0);
	}
#endif
	traceRayEXT(uScene, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsSkipClosestHitShaderEXT, MASK_SHADOW, 1, 2, 1, o, 0.0, d, tmax, 1);
#ifdef PT_CLOCK
	gTk[4] += shadow.ticks;
#endif
	return shadow.hit != 0 ? vec3(0.0) : shadow.T;
}
#endif

// Light arriving from a directional / point / spot light without shadows (same falloff as the raster engine)
vec3 punctualLight(Light l, vec3 P, out vec3 d, out float dist) {
	int type = int(l.DirType.w);
	if (type == 0) { d = normalize(-l.DirType.xyz); dist = 1e7; return l.Color.rgb * l.Color.w; }
	vec3 v = l.PosRange.xyz - P;
	dist = length(v);
	d = v / max(dist, 1e-4);
	float range = max(l.PosRange.w, 1e-3), x = dist / range;
	float att = clamp(1.0 - x * x * x * x, 0.0, 1.0);
	att = att * att / (dist * dist + 1e-4) / max(range * range * 0.01, 1.0);
	if (type == 2) {
		float k = clamp((dot(-d, normalize(l.DirType.xyz)) - l.Cone.y) / max(l.Cone.x - l.Cone.y, 1e-4), 0.0, 1.0);
		att *= k * k * (3.0 - 2.0 * k);
	}
	return l.Color.rgb * (l.Color.w * att);
}
// Soft shadows: the light is a small sphere, the sun a disk
void softenLight(Light l, vec3 P, vec2 u, inout vec3 d, inout float dist) {
	vec3 t, b;
	basis(d, t, b);
	float r = sqrt(u.x), a = 2.0 * PI * u.y;
	if (int(l.DirType.w) == 0) {
		float c = mix(1.0, F.Params.y, u.x), s = sqrt(max(1.0 - c * c, 0.0));
		d = normalize(d * c + (t * cos(a) + b * sin(a)) * s);
		return;
	}
	vec3 target = l.PosRange.xyz + (t * cos(a) + b * sin(a)) * (r * min(F.Params.z, dist * 0.5));
	vec3 v = target - P;
	dist = length(v);
	d = v / max(dist, 1e-5);
	dist = max(dist - max(l.Axis.w, 0.0), 0.0) * 0.9995;
}

// ---- Environment importance sampling ----
float envPdf(vec3 d) {
	if (F.Env.z < 0.5 || F.EnvDist.z <= 0.0) return 0.0;
	int w = int(F.EnvDist.x), h = int(F.EnvDist.y);
	vec2 uv = envUV(d);
	int x = clamp(int(uv.x * w), 0, w - 1), y = clamp(int(uv.y * h), 0, h - 1);
	float st = sin(PI * (float(y) + 0.5) / float(h));
	return EnvCdf[ENV_AT + h + w * h + y * w + x] / max(st, 1e-4);
}
// `start`: where in [0, count) the values of each of `count` equal parts begin
int cdfFind(int first, int count, float u, int start) {
	int part = clamp(int(u * float(count)), 0, count - 1);
	int lo = floatBitsToInt(EnvCdf[ENV_AT + start + part]), hi = part + 1 < count ? floatBitsToInt(EnvCdf[ENV_AT + start + part + 1]) : count - 1;
	while (lo < hi) { int mid = (lo + hi) >> 1; if (EnvCdf[ENV_AT + first + mid] < u) lo = mid + 1; else hi = mid; }
	return lo;
}
vec3 envSample(vec2 u, vec2 v, out float pdf) {
	int w = int(F.EnvDist.x), h = int(F.EnvDist.y);
	int starts = h + 2 * w * h, y = cdfFind(0, h, u.x, starts), x = cdfFind(h + y * w, w, u.y, starts + h + y * w);
	vec2 uv = (vec2(x, y) + v) / vec2(w, h);
	float phi = (uv.x - 0.5) * 2.0 * PI, th = uv.y * PI;
	vec3 d = envUnrotate(vec3(sin(th) * cos(phi), cos(th), sin(th) * sin(phi)));
	pdf = envPdf(d);
	return d;
}

// ---- Emissive triangles ----
void emissiveTriangle(Instance o, int prim, out vec3 p0, out vec3 p1, out vec3 p2) {
	uvec3 idx = o.Indices.i[prim];
	p0 = (o.Model * vec4(o.Vertices.v[idx.x].P, 1.0)).xyz;
	p1 = (o.Model * vec4(o.Vertices.v[idx.y].P, 1.0)).xyz;
	p2 = (o.Model * vec4(o.Vertices.v[idx.z].P, 1.0)).xyz;
}
// ---- Which emissive mesh: by power and distance, going down a tree of boxes. The probability of any of them is known
float nodeImportance(int n, vec3 from) {
	vec4 s = LN[n].Sphere;
	vec3 v = from - s.xyz;
	return LN[n].Power / max(max(dot(v, v), s.w), 1e-6);
}
float gCut[16];          // importance of the boxes from a point that several samples share (gCutCount 0: not known)
int gCutCount = 0;
int findTriangle(CdfRef cdf, int count, float x) {
	int part = clamp(int(x * float(count)), 0, count - 1);
	int lo = floatBitsToInt(cdf.c[count + part]), hi = part + 1 < count ? floatBitsToInt(cdf.c[count + part + 1]) : count - 1;
	while (lo < hi) { int mid = (lo + hi) >> 1; if (cdf.c[mid] < x) lo = mid + 1; else hi = mid; }
	return lo;
}
int pickEmissive(vec3 from, float x, out float prob) {
	if ((F.Quality.z & FLAG_LIGHT_TREE) == 0) {
		int lo = 0, hi = F.Counts.y - 1;
		while (lo < hi) { int mid = (lo + hi) >> 1; if (EL[mid].Cdf < x) lo = mid + 1; else hi = mid; }
		prob = EL[lo].Prob;
		return lo;
	}
	// First a list of boxes, all of them looked at (far from the top of a tree the boxes are too big to tell anything)
	int cut = int(F.Caustic2.z), n = cut - 1;
	float sum = 0.0, chosen = 0.0;
	for (int i = 0; i < cut; i++) {
		float w = i < gCutCount ? gCut[i] : nodeImportance(i, from);
		sum += w;
		float p = w / max(sum, 1e-30);
		if (x < p) { n = i; chosen = w; x /= p; }
		else x = (x - p) / max(1.0 - p, 1e-7);
	}
	x = clamp(x, 0.0, 0.9999999);
	prob = max(chosen / max(sum, 1e-30), 1e-6);
	for (int depth = 0; depth < 32 && LN[n].Child >= 0; depth++) {
		int c = LN[n].Child;
		float a = nodeImportance(c, from), b = nodeImportance(c + 1, from), p = clamp(a / max(a + b, 1e-30), 1e-4, 1.0 - 1e-4);
		if (x < p) { n = c; prob *= p; x /= p; }
		else { n = c + 1; prob *= 1.0 - p; x = (x - p) / (1.0 - p); }
	}
	return ~LN[n].Child;
}
float emissiveProb(int light, vec3 from) {
	if ((F.Quality.z & FLAG_LIGHT_TREE) == 0) return EL[light].Prob;
	uint trail = EL[light].Trail;
	int cut = int(F.Caustic2.z), n = int(trail & 63u);
	trail >>= 6;
	float sum = 0.0;
	for (int i = 0; i < cut; i++) sum += nodeImportance(i, from);
	float prob = max(nodeImportance(n, from) / max(sum, 1e-30), 1e-6);
	for (int depth = 0; depth < 32 && LN[n].Child >= 0; depth++) {
		int c = LN[n].Child;
		float a = nodeImportance(c, from), b = nodeImportance(c + 1, from), p = clamp(a / max(a + b, 1e-30), 1e-4, 1.0 - 1e-4);
		if ((trail & 1u) == 0u) { n = c; prob *= p; }
		else { n = c + 1; prob *= 1.0 - p; }
		trail >>= 1;
	}
	return prob;
}
// Density (solid angle from `from`) of choosing this point of an emissive triangle
float trianglePdf(Instance o, int prim, vec3 from, vec3 P, float prob);
float emissivePdf(int inst, int prim, vec3 from, vec3 P) {
	if (I[inst].Light < 0) return 0.0;
	return trianglePdf(I[inst], prim, from, P, emissiveProb(I[inst].Light, from));
}
float trianglePdf(Instance o, int prim, vec3 from, vec3 P, float prob) {
	float tri = o.Cdf.c[prim] - (prim > 0 ? o.Cdf.c[prim - 1] : 0.0);
	vec3 p0, p1, p2;
	emissiveTriangle(o, prim, p0, p1, p2);
	vec3 n = cross(p1 - p0, p2 - p0);
	float area2 = length(n);
	vec3 v = P - from;
	float d2 = dot(v, v);
	float c = abs(dot(n / max(area2, 1e-20), v)) / sqrt(max(d2, 1e-20));
	return prob * tri * d2 / max(0.5 * area2 * c, 1e-12);
}
float powerHeuristic(float a, float b) { float a2 = a * a; return a2 / max(a2 + b * b, 1e-20); }

// Direct light at a surface: up to 3 shadow rays, traced once the surface is not needed any more
// (what is alive across a trace call is saved and restored). `all`: every kind of light, or one at random
struct ShadowJob { vec3 d; float tmax; vec3 D; vec3 S; int inst; int prim; vec2 bary; };
struct Jobs { ShadowJob j[3]; int n; };   // (instance -1: 1 in `prim` = sun, point or spot light)
void addJob(inout Jobs J, vec3 d, float tmax, vec3 D, vec3 S, int inst, int prim, vec2 bary) { J.j[J.n] = ShadowJob(d, tmax, D, S, inst, prim, bary); J.n++; }
bool gSeparate = false;   // sun, point and spot lights apart...
vec3 gSunLight = vec3(0.0);   // ...here
bool gApart = false;      // their diffuse light without shadows goes here instead (the shadows are traced by another pass)
vec3 gUnshadowed = vec3(0.0);
bool gReuse = false;      // the diffuse light of emissive meshes and the sky too (reservoirs)
bool gFocusing = false;   // the surface sends focused light: what the photons bring is left out
)GLSL"
	R"GLSL(// Diffuse part of evalBsdf alone
vec3 evalDiffuse(Surf s, vec3 L) {
	float nl = dot(s.N, L);
	if (nl <= 0.0 || dot(s.Ng, L) <= 0.0) return s.translucent > 0.0 && dot(s.Ng, L) < 0.0 ? s.diffuse * (s.translucent * max(-nl, 0.0) / PI) : vec3(0.0);
	float vh = max(dot(s.V, normalize(s.V + L)), 1e-4);
	vec3 base = (1.0 - schlick(s.F0, s.f90, vh)) * s.diffuse * ((1.0 - s.translucent) * (1.0 - s.sssWeight) / PI);
	if (s.coat > 0.0) base *= s.coatTint * (1.0 - s.coat * (s.coatF0 + (1.0 - s.coatF0) * pow5(1.0 - vh)));
	return base * nl;
}
// How much light from L would give, roughly and with few operations: to choose among lights (only what is above zero where the BSDF is)
struct Rough { float kd, kt, ks, a2, kc, c2, kh, nv; };
Rough roughOf(Surf s) {
	Rough r;
	r.kd = luma(s.diffuse) * (1.0 - s.translucent) * (1.0 - s.sssWeight) / PI;
	r.kt = luma(s.diffuse) * s.translucent / PI;
	r.nv = max(dot(s.N, s.V), 0.05);
	r.ks = luma(specularF(s, clamp(r.nv, 0.0, 1.0)));
	r.a2 = s.ax * s.ay;
	r.kc = s.coat * 0.05; r.c2 = s.coatA * s.coatA;
	r.kh = s.sheen * luma(s.sheenTint) * 0.1;
	return r;
}
float roughWeight(Rough r, Surf s, vec3 L, bool diffuse) {
	float nl = dot(s.N, L), side = dot(s.Ng, L);
	if (nl <= 0.0 || side <= 0.0) return side < 0.0 && diffuse ? r.kt * max(-nl, 0.0) : 0.0;
	float nh = dot(s.N, normalize(s.V + L)), x = nh * nh;
	float f = x * (r.a2 * r.a2 - 1.0) + 1.0;
	float w = r.ks * r.a2 * r.a2 / max(f * f, 1e-9) / (4.0 * PI * max(r.nv, nl));
	if (r.kc > 0.0) { float g = x * (r.c2 * r.c2 - 1.0) + 1.0; w += r.kc * r.c2 * r.c2 / max(g * g, 1e-9) / (4.0 * PI * max(r.nv, nl)); }
	w += r.kh * nl + 1e-5 * nl;
	if (diffuse) w += r.kd * nl;
	return w;
}
void directLight(Surf s, bool all, inout Jobs J, out float categoryProb) {
	J.n = 0;
	bool hasP = F.Counts.x > 0, hasE = F.Counts.y > 0 && (F.Quality.z & FLAG_NO_EMISSIVE_LIGHT) == 0, hasS = F.EnvDist.z > 0.0;
	bool polished = s.mirror && s.coat <= 0.0 && s.sheen <= 0.0 && s.translucent <= 0.0 && max3(s.diffuse) <= 0.0;
	int n = (hasP ? 1 : 0) + (hasE ? 1 : 0) + (hasS ? 1 : 0);
	categoryProb = 1.0;
	vec4 u = rnd4();
	if (!all && n > 1) {
		int pick = min(int(u.w * float(n)), n - 1);
		categoryProb = 1.0 / float(n);
		if (hasP && pick-- != 0) hasP = false;
		if (hasE && pick-- != 0) hasE = false;
		if (hasS && pick-- != 0) hasS = false;
	}
	float scale = 1.0 / categoryProb;
	if (polished) hasE = hasS = false;

	if (hasP) {
		// One light, chosen by what it gives here
		int count = F.Counts.x, m = min(count, 16);
		float sum = 0.0, chosenW = 0.0, x = u.x;
		int chosen = -1;
		uint h = hashCombine(gPixelSeed, gIndex * 977u + gDim);
		Rough rough_ = roughOf(s);
		for (int k = 0; k < m; k++) {
			int i = k;
			if (count > 16) { h = hashU(h + uint(k)); i = int(h % uint(count)); }
			vec3 d;
			float dist;
			vec3 Li = punctualLight(L[i], s.P, d, dist);
			if (max3(Li) <= 0.0) continue;
			if (gApart) gUnshadowed += evalDiffuse(s, d) * Li * (float(count) / float(m));
			float w = roughWeight(rough_, s, d, !gApart) * luma(Li);
			if (w <= 0.0) continue;
			sum += w;
			// Reservoir
			float p = w / sum;
			if (x < p) { chosen = i; chosenW = w; x /= p; }
			else x = (x - p) / max(1.0 - p, 1e-6);
		}
		if (chosen >= 0) {
			Light l = L[chosen];
			vec3 d, ds;
			float dist, distS;
			vec3 Li = punctualLight(l, s.P, d, dist);
			ds = d; distS = dist;
			softenLight(l, s.P, u.yz, ds, distS);
			Eval e = evalBsdf(s, d, true);
			if (gFocusing) e.spec = vec3(0.0);
			if (gApart) e.diff = vec3(0.0);
			vec3 k = Li * (sum / chosenW * float(count) / float(m) * scale);
			addJob(J, ds, l.Cone.w > 0.5 ? -1.0 : distS, e.diff * k, e.spec * k, -1, 1, vec2(0.0));   // tmax < 0: no shadows
		}
	}
	if (hasE) {
		vec4 v = rnd4();
		float chosenProb;
		EmissiveLight el = EL[pickEmissive(s.P, v.x, chosenProb)];
		Instance o = I[el.Instance];
		int tl = findTriangle(o.Cdf, int(el.Triangles), v.y);
		vec3 p0, p1, p2;
		emissiveTriangle(o, tl, p0, p1, p2);
		float r = sqrt(v.z);
		vec2 b = vec2(r * (1.0 - v.w), r * v.w);
		vec3 q = p0 * (1.0 - b.x - b.y) + p1 * b.x + p2 * b.y;
		vec3 d = q - s.P;
		float dist = length(d);
		d /= max(dist, 1e-6);
		Eval e = evalBsdf(s, d, false);
		if (gReuse) e.diff = vec3(0.0);
		float pdf = trianglePdf(o, tl, s.P, q, chosenProb);
		if (pdf > 0.0 && max3(e.diff + e.spec) > 0.0 && !(el.Instance == s.inst && tl == s.prim)) {
			float k = powerHeuristic(pdf * categoryProb, e.pdf) / pdf * scale * F.Params.w;
			addJob(J, d, max(dist * 0.9995 - 1e-4, 0.0), e.diff * k, e.spec * k, el.Instance, tl, b);
		}
	}
	if (hasS) {
		vec4 v = rnd4();
		float pdf;
		vec3 d = envSample(v.xy, v.zw, pdf);
		Eval e = evalBsdf(s, d, false);
		if (gReuse) e.diff = vec3(0.0);
		if (pdf > 0.0 && max3(e.diff + e.spec) > 0.0) {
			vec3 c = envSky(d, 0.0);
			if (gFocusing) c *= causticLimit(c);
			vec3 k = c * (powerHeuristic(pdf * categoryProb, e.pdf) / pdf * scale);
			addJob(J, d, 1e7, e.diff * k, e.spec * k, -1, 0, vec2(0.0));
		}
	}
}

// One shadow ray instead of one per kind of light: chosen by what each would give without shadows.
// Each candidate keeps its own MIS weight, so the expected value is the same
void pickJob(inout Jobs J) {
	if (F.Filter.z < 0.5 || J.n < 2) return;
	float w[3], sum = 0.0;
	for (int i = 0; i < J.n; i++) {
		w[i] = luma(J.j[i].D + J.j[i].S);
		if (J.j[i].inst >= 0) w[i] *= EL[I[J.j[i].inst].Light].Radiance;
		sum += w[i];
	}
	if (sum <= 0.0) { J.n = 0; return; }
	float x = rnd4().x * sum;
	int k = J.n - 1;
	for (int i = 0; i < J.n - 1; i++) { if (x < w[i]) { k = i; break; } x -= w[i]; }
	if (w[k] <= 0.0) { J.n = 0; return; }
	float scale = sum / w[k];
	J.j[0] = J.j[k];
	J.j[0].D *= scale;
	J.j[0].S *= scale;
	J.n = 1;
}

#ifndef NO_TRACE
void traceJobs(Jobs J, vec3 P, vec3 Ng, out vec3 D, out vec3 S) {
	D = vec3(0.0);
	S = vec3(0.0);
	gSunLight = vec3(0.0);
	for (int i = 0; i < J.n; i++) {
		ShadowJob j = J.j[i];
		uint tv = TNOW();
		vec3 vis = j.tmax < 0.0 ? vec3(1.0) : visibility(P, Ng, j.d, j.tmax);
		TADD(3, tv);
		if (max3(vis) <= 0.0) continue;
		if (j.inst >= 0) {
			EmissiveLight el = EL[I[j.inst].Light];
			if (el.Uniform > 0.5) vis *= el.Color;
			else {
				// What the emitter gives at that point
				COUNT(cCall);
				query.inst = j.inst; query.prim = j.prim; query.bary = j.bary; query.cone = 0.01; query.from = P; query.value = vec3(0.0);
				uint tc = TNOW();
				executeCallableEXT(I[j.inst].Group, 2);
				TADD(11, tc);
				vis *= query.value;
			}
			if (gFocusing) vis *= causticLimit(vis * F.Params.w);
		}
		if (gSeparate && j.inst < 0 && j.prim == 1) gSunLight += j.D * vis; else D += j.D * vis;
		S += j.S * vis;
	}
}
#endif

// Surfaces whose outgoing light hardly depends on the direction
bool cacheable(Surf s) { return s.trans < 0.05 && s.metallic < 0.4 && s.rough > 0.2 && s.sssWeight < 0.05 && s.translucent < 0.05 && max3(s.volA + s.volS) <= 0.0; }

// ---- Subsurface: random walk inside the object (Chiang et al.), ray queries against its own mesh ----
bool walkStep(int inst, vec3 o, vec3 d, float tmax, out float t, out vec3 n) {
	COUNT(cSss);
	rayQueryEXT q;
	rayQueryInitializeEXT(q, uScene, gl_RayFlagsOpaqueEXT, MASK_RADIANCE, o, 0.0, d, tmax);
	rayQueryProceedEXT(q);
	if (rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionTriangleEXT) return false;
	t = rayQueryGetIntersectionTEXT(q, true);
	Instance i = I[rayQueryGetIntersectionInstanceCustomIndexEXT(q, true)];
	vec3 p0, p1, p2;
	emissiveTriangle(i, rayQueryGetIntersectionPrimitiveIndexEXT(q, true), p0, p1, p2);
	n = normalize(cross(p1 - p0, p2 - p0));
	return true;
}
// Returns the weight; P and N of the exit point. Surfaces that are not closed behave as diffuse
vec3 subsurface(vec3 sP, vec3 sN, vec3 sNg, int sInst, vec3 albedo, vec3 radius, out vec3 P, out vec3 N) {
	vec3 A = clamp(albedo, vec3(0.001), vec3(0.999));
	vec3 r = max(radius, vec3(1e-4));
	vec3 k = 1.9 - A + 3.5 * (A - 0.8) * (A - 0.8);
	vec3 sigmaT = 1.0 / (r * k);
	vec3 alpha = 1.0 - exp(A * (-5.09406 + A * (2.61188 - A * 4.31805)));
	P = sP; N = sN;
	vec3 o = offsetRay(sP, -sNg);
	vec4 u = rnd4();
	vec3 d = cosineSample(-sN, u.xy);
	if (dot(d, sNg) >= 0.0) d = -sNg;
	vec3 T = vec3(1.0);
	uint h = hashCombine(gPixelSeed, gIndex * 7919u + gDim);
	for (int i = 0; i < 32; i++) {
		h = hashU(h + 1u); float r0 = float(h >> 8) / 16777216.0;
		h = hashU(h + 1u); float r1 = float(h >> 8) / 16777216.0;
		// Channel by throughput x albedo
		vec3 w = T * alpha;
		float sum = w.r + w.g + w.b;
		if (sum <= 1e-6) return vec3(0.0);
		w /= sum;
		int ch = r0 < w.r ? 0 : r0 < w.r + w.g ? 1 : 2;
		float dist = -log(max(1.0 - r1, 1e-7)) / sigmaT[ch];
		float t;
		vec3 n;
		bool hit = walkStep(sInst, o, d, dist, t, n);
		if (!hit && i == 0) {
			// No body behind the surface?
			float far; vec3 fn;
			if (!walkStep(sInst, o, d, 1e5, far, fn)) return A;
		}
		if (hit) {
			vec3 tr = exp(-sigmaT * t);
			T *= tr / max(dot(tr, w), 1e-8);
			P = o + d * t;
			N = dot(n, d) > 0.0 ? n : -n;
			return min(T, vec3(8.0));
		}
		vec3 tr = exp(-sigmaT * dist);
		T *= alpha * sigmaT * tr / max(dot(sigmaT * tr, w), 1e-8);
		o += d * dist;
		h = hashU(h + 1u); float z = 1.0 - 2.0 * float(h >> 8) / 16777216.0;
		h = hashU(h + 1u); float a = 2.0 * PI * float(h >> 8) / 16777216.0;
		float st = sqrt(max(1.0 - z * z, 0.0));
		d = vec3(st * cos(a), st * sin(a), z);
		if (i > 3) {
			float q = min(max3(T * alpha), 0.97);
			h = hashU(h + 1u);
			if (float(h >> 8) / 16777216.0 > q) return vec3(0.0);
			T /= q;
		}
	}
	return vec3(0.0);
}
)GLSL";

	inline const char* kRaygen = R"GLSL(
vec3 clampLuma(vec3 c, float m) { float l = max3(c); return m > 0.0 && l > m ? c * (m / l) : c; }
vec3 safe(vec3 c) { return any(isnan(c)) || any(isinf(c)) ? vec3(0.0) : max(c, vec3(0.0)); }

void cameraRay(vec2 pixel, vec4 lens, out vec3 o, out vec3 d) {
	vec2 ndc = pixel * F.Size.zw * 2.0 - 1.0;
	vec4 a = F.InvViewProj * vec4(ndc, -1.0, 1.0), b = F.InvViewProj * vec4(ndc, 1.0, 1.0);
	o = a.xyz / a.w;
	d = normalize(b.xyz / b.w - o);
	if (F.Accum.w != 0 && F.CamRight.w > 0.0) {
		// Thin lens: every ray meets its pinhole ray at the focal plane
		float cf = max(dot(d, F.CamForward.xyz), 1e-4);
		vec3 eye = F.CamPos.w > 0.5 ? o : F.CamPos.xyz;
		vec3 focus = eye + d * (F.CamUp.w / cf);
		vec2 p;
		int blades = int(F.CamForward.w);
		if (blades >= 3) {
			// Polygon aperture
			float n = float(blades), k = floor(lens.z * n), f = fract(lens.z * n);
			float r = sqrt(lens.w), a0 = 2.0 * PI * k / n, a1 = 2.0 * PI * (k + 1.0) / n;
			p = (vec2(cos(a0), sin(a0)) * (1.0 - f) + vec2(cos(a1), sin(a1)) * f) * r;
		}
		else { float r = sqrt(lens.z), th = 2.0 * PI * lens.w; p = r * vec2(cos(th), sin(th)); }
		p *= F.CamRight.w;
		vec3 shift = F.CamRight.xyz * p.x + F.CamUp.xyz * p.y;
		float nearT = distance(o, eye);
		d = normalize(focus - (eye + shift));
		o = eye + shift + d * nearT;
	}
}

// Between voxels by chance: no visible blocks
vec3 cacheJitter(vec3 P, vec3 N) {
	int level;
	float size = cacheVoxel(P, level);
	vec3 t, b;
	basis(N, t, b);
	uint h = hashCombine(gPixelSeed, gIndex * 5557u + gDim);
	h = hashU(h); float x = float(h >> 8) / 16777216.0 - 0.5;
	h = hashU(h + 1u); float y = float(h >> 8) / 16777216.0 - 0.5;
	return P + (t * x + b * y) * size;
}
bool gCached;          // the ray ended in the cache...
vec3 gCachedL;         // ...with this light
float gCachedT;
#ifndef NO_TRACE
float gTMax = 1e7;       // of the next trace, when where it ends is already known
void traceIt(vec3 o, vec3 d, uint kind, float cone, float spread, bool first, bool useCache) {
	gCached = false;
	COUNT(cRadiance);
	payload.t = -1.0;
	payload.bary = gPx.x | (gPx.y << 16);
	payload.d[0] = kind;
	payload.d[1] = floatBitsToUint(cone);
	payload.d[2] = floatBitsToUint(spread);
	payload.d[3] = hashCombine(gPixelSeed, gIndex * 131u + gDim);
#ifdef REORDER
	if (first) { traceRayEXT(uScene, gl_RayFlagsNoneEXT, MASK_RADIANCE, 0, 2, 0, o, 0.0, d, 1e7, 0); return; }
	hitObjectNV ho;
	hitObjectTraceRayNV(ho, uScene, gl_RayFlagsNoneEXT, MASK_RADIANCE, 0, 2, 0, o, 0.0, d, gTMax, 0);
	if (useCache && (F.Quality.z & FLAG_SKIP_SHADING) != 0 && hitObjectIsHitNV(ho)) {
		// The surface does not even need its material when the cache knows what leaves it
		Instance ins = I[hitObjectGetInstanceCustomIndexNV(ho)];
		float t = hitObjectGetRayTMaxNV(ho);
		int level;
		if (mod(ins.Pad, 2.0) < 0.5 && t > cacheVoxel(o, level)) {
			vec3 p0, p1, p2;
			emissiveTriangle(ins, hitObjectGetPrimitiveIndexNV(ho), p0, p1, p2);
			vec3 n = normalize(cross(p1 - p0, p2 - p0));
			if (dot(n, d) > 0.0) n = -n;
			vec3 P = o + d * t;
			if (cacheGet(cacheJitter(P, n), n, gCachedL)) { gCached = true; gCachedT = t; payload.t = t; COUNT(cSaved); return; }
		}
	}
	reorderThreadNV(ho);
	hitObjectExecuteShaderNV(ho, 0);
#else
	traceRayEXT(uScene, gl_RayFlagsNoneEXT, MASK_RADIANCE, 0, 2, 0, o, 0.0, d, gTMax, 0);
#endif
	gTMax = 1e7;
}
void trace(vec3 o, vec3 d, uint kind, float cone, float spread, bool first, bool useCache) {
#ifdef PT_CLOCK
	uint t0 = TNOW();
	payload.d[26] = 0u;
	traceIt(o, d, kind, cone, spread, first, useCache);
	gTk[1] += TNOW() - t0;
	gTk[13]++;
	if (gCached) gTk[14]++;
	gTk[2] += payload.d[26];
#else
	traceIt(o, d, kind, cone, spread, first, useCache);
#endif
}
#endif

)GLSL";

	inline const char* kPathCommon = R"GLSL(
const uint PRIMARY = 1u, SUPPRESS = 2u, SCATTERED = 4u, IN_VOLUME = 8u, CH_DIFFUSE = 16u, CH_SPECULAR = 32u, FOCUSED = 128u;   // FOCUSED: light found now comes through a caster
// (the samples that only some pixels take have a sequence of their own, three points per frame: a stride of two or
// four of the same one would always fall in the same part of it)
void pathSeed(ivec2 px, int smp, bool extra) {
	gPixelSeed = hashU(uint(px.x) + uint(px.y) * 65537u + (extra ? 0x3C6EF372u : 0u));
	gIndex = uint(F.Accum.x + smp);
	if (F.Adapt.y > 0.0 && smp >= F.Quality.y) {
		gPixelSeed = hashU(gPixelSeed ^ 0x9E3779B9u);
		gIndex = uint(int(F.Adapt.z) + smp - F.Quality.y);
	}
}
#ifdef SPLIT_ONE
// (several threads of the same pixel: each keeps what it adds, and another pass adds it)
vec4 gOne[4] = vec4[](vec4(0.0), vec4(0.0), vec4(0.0), vec4(0.0));
void addImage(int img, ivec2 px, vec4 v) { if (img == IMG_DIFF) gOne[0] += v; else if (img == IMG_SPEC) gOne[1] += v; else if (img == IMG_EMIT) gOne[2] += v; else if (img == IMG_SUN) gOne[3] += v; }
#else
void addImage(int img, ivec2 px, vec4 v) { imageStore(uImg[img], px, imageLoad(uImg[img], px) + v); }
#endif
// Probability of every kind of light at a vertex (all of them at the first one)
float categoryOf(uint depth) {
	if (depth <= 1u) return 1.0;
	int n = (F.Counts.x > 0 ? 1 : 0) + (F.Counts.y > 0 && (F.Quality.z & FLAG_NO_EMISSIVE_LIGHT) == 0 ? 1 : 0) + (F.EnvDist.z > 0.0 ? 1 : 0);
	return n > 1 ? 1.0 / float(n) : 1.0;
}
bool lookThrough(Surf s) {
	return (F.Quality.z & FLAG_THROUGH) != 0 && s.rough < 0.1 && s.coat <= 0.0 && s.sheen <= 0.0 && ((s.trans > 0.95 && s.refr) || s.metallic > 0.95) && max3(s.diffuse) < 0.01;
}
void onlyLobe(inout Surf s, bool reflection) {
	s.pD = s.pC = s.pH = s.pL = s.pX = 0.0;
	s.pS = reflection ? 1.0 : 0.0;
	s.pT = reflection ? 0.0 : 1.0;
}
void finishPixel(ivec2 px, int spp) {
	float inv = 1.0 / float(spp);
	vec4 sumD = imageLoad(uImg[IMG_DIFF], px) * inv, sumS = imageLoad(uImg[IMG_SPEC], px) * inv, sumE = imageLoad(uImg[IMG_EMIT], px) * inv, sumP = imageLoad(uImg[IMG_SUN], px) * inv;

	// Progressive image
	if (F.Accum.z != 0) {
		vec4 prev = F.Accum.y > 0 ? imageLoad(uImg[IMG_ACCUM], px) : vec4(0.0);
		float n = float(F.Accum.y);
		imageStore(uImg[IMG_ACCUM], px, (prev * n + vec4(sumE.rgb + sumD.rgb + sumS.rgb + sumP.rgb, sumE.a) * float(spp)) / (n + float(spp)));
	}
	if (F.Quality.w > 0 && F.Quality.w < 7) { sumE = sumE * float(spp); sumD = sumS = sumP = vec4(0.0); }
	if (F.Quality.w == 7) { sumE = vec4(0.0); sumS = vec4(0.0); }
	if (F.Quality.w == 8) sumE = sumD = sumP = vec4(0.0);
	imageStore(uImg[IMG_DIFF], px, vec4(sumD.rgb / imageLoad(uImg[IMG_DALB], px).rgb, sumD.a));
	imageStore(uImg[IMG_SUN], px, vec4(sumP.rgb / imageLoad(uImg[IMG_DALB], px).rgb, sumP.a));
	imageStore(uImg[IMG_SPEC], px, vec4(sumS.rgb / imageLoad(uImg[IMG_SALB], px).rgb, sumS.a));
	imageStore(uImg[IMG_EMIT], px, sumE);

	// Depth and entity at the pixel center (picking, outline, 2D layers)
	{
		vec3 o, d;
		vec2 ndc = (vec2(px) + 0.5) * F.Size.zw * 2.0 - 1.0;
		vec4 a = F.InvViewProj * vec4(ndc, -1.0, 1.0), b = F.InvViewProj * vec4(ndc, 1.0, 1.0);
		o = a.xyz / a.w;
		d = normalize(b.xyz / b.w - o);
		rayQueryEXT q;
		rayQueryInitializeEXT(q, uScene, gl_RayFlagsOpaqueEXT, MASK_RADIANCE, o, 0.0, d, 1e7);
		rayQueryProceedEXT(q);
		float depth = 1.0;
		int entity = -1;
		if (rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionTriangleEXT) {
			vec4 c = F.ViewProj * vec4(o + d * rayQueryGetIntersectionTEXT(q, true), 1.0);
			depth = clamp(c.z / c.w * 0.5 + 0.5, 0.0, 1.0);
			entity = I[rayQueryGetIntersectionInstanceCustomIndexEXT(q, true)].Entity;
		}
		imageStore(uImg[IMG_AUX], px, vec4(depth, intBitsToFloat(entity), 0.0, 0.0));
	}
}
)GLSL";

	// A path between its first surface and the next: what the passes of the split tracer hand over
	inline const char* kSplit = R"GLSL(
#ifdef NO_TRACE
#extension GL_KHR_shader_subgroup_arithmetic : require
#endif
// 40 bytes: O, direction, T and density of the last choice as halves, flags + kind of ray + counts, dimension + state + share, cone, distance.
// (the depth is always 1; no volume, no straight distance)
struct PathRec { vec3 O; uint D; uvec2 TP; uint Path; uint Info; uint Cones; float Hit; };
layout(set = 0, binding = 19, scalar) buffer PathB { PathRec PR[]; };
layout(set = 0, binding = 20, scalar) buffer QueueB { uvec4 QCmd[15]; uint QI[]; };   // indirect commands (the last one: groups for the rays of the paths only some pixels take, how many), then: rays left to shade | pixels for the general path | pixel, shadow rays that need materials | those paths: first and how many of a pixel | pixel and which of its own (the top bit: of a second path) | lists of the second paths
// The visible surface of a pixel: its samples share it. Only what plain surfaces need (t < 0: sky, < -1.5: for the general path)
struct Visible { float t; int inst; int prim; uint bary; vec3 P; uint d[15]; uint behind; };   // (P: computed again it is rounded in another way, and some surfaces shadow themselves)
layout(set = 0, binding = 23, scalar) buffer VisibleB { Visible VB[]; };
HitPayload visiblePayload(Visible v) {
	HitPayload p;
	p.t = v.t; p.inst = v.inst; p.prim = v.prim; p.bary = v.bary;
	for (int i = 0; i < 7; i++) p.d[i] = v.d[i];
	vec2 h = unpackHalf2x16(v.d[14]);
	p.d[7] = p.d[8] = p.d[9] = 0u;
	p.d[10] = packHalf2x16(vec2(0.0, h.y));
	p.d[11] = packHalf2x16(vec2(1.0, 0.0));
	p.d[12] = packHalf2x16(vec2(0.0, h.x));
	for (int i = 0; i < 4; i++) p.d[13 + i] = v.d[7 + i];
	for (int i = 0; i < 3; i++) p.d[17 + i] = v.d[11 + i];
	for (int i = 20; i < 27; i++) p.d[i] = 0u;
	return p;
}
const uint REC_VALID = 0x8000u;
// A finished one: O = light, Hit = distance of the first ray, TP.x = what it adds to the emitted fraction
const uint REC_DONE = 0x4000u;
// To half floats up or down by chance: exact on average (packHalf cuts: a surface of one color would lose the same on every path)
vec3 ditherHalf(vec3 v) {
	uint h = hashU(hashCombine(gPixelSeed, gIndex * 3571u + gDim)), g = hashU(h + 1u);
	return uintBitsToFloat((floatBitsToUint(v) + uvec3(h & 0x1FFFu, (h >> 13) & 0x1FFFu, g & 0x1FFFu)) & 0xFFFFE000u);
}
PathRec makeRec(vec3 o, vec3 d, uint flags, uint bits, vec3 T, float pdf, float share, vec2 cone, uint dim) {
	vec4 tp = min(vec4(ditherHalf(T), pdf), vec4(65000.0));
	return PathRec(o, packDir(d), uvec2(packHalf2x16(tp.xy), packHalf2x16(tp.zw)), (flags & 255u) | ((bits & 255u) << 8) | (bits & 0xFFFF0000u),
		(dim & 0x3FFu) | REC_VALID | (packHalf2x16(vec2(0.0, share)) & 0xFFFF0000u), packHalf2x16(cone), -1.0);   // (no distance: not traced yet)
}
float recShare(uint info) { return unpackHalf2x16(info).y; }
uint recBits(uint path, uint info) { return ((path >> 8) & 255u) | (((info >> 10) & 15u) + 1u << 8) | (path & 0xFFFF0000u); }   // (dimension 10 bits, depth - 1 in 4)
#ifdef NO_TRACE
layout(push_constant) uniform SplitPush { ivec4 Batch; };                         // first sample, samples at once, last of the frame, samples the lists were made for (+ 65536: the general path takes its pixels from a list)
#else
layout(push_constant) uniform SplitPush { layout(offset = 32) ivec4 Batch; };
#endif
uint perLayer() { return uint(F.Size.x) * uint(F.Size.y); }
// No layers: the first bounces are traced while shading, and the records of the paths that go on are all in the list that belongs to pixels
bool noLayers() { return (Batch.w & 0xFFFF) == 0; }
uint complexList() { return uint(Batch.w & 0xFFFF) * perLayer() + uint(F.Adapt2.x); }
uint restList() { return complexList() + perLayer(); }
// The records of a sample are together (the ones of the paths that only some pixels take, at the end and packed)
uint moreList() { return restList() + 2u * perLayer(); }
uint morePixels() { return moreList() + perLayer(); }
// Records of the second paths of glass: the next one of the same pixel, and the first one of every pixel
uint moreNext() { return morePixels() + uint(F.Adapt2.x); }
uint moreHeads() { return moreNext() + uint(F.Adapt2.x); }
// Light of the pass that shades visible surfaces that needs materials (colored shadows, textured emission): pixels (which, first one + 1), then
// 13 each: next + 1, kind (1 the shadow crosses something, 2 sun and punctual), origin, direction, distance, D and S (halves), instance, triangle, where
uint jobPixels() { return moreHeads() + perLayer(); }
uint jobList() { return jobPixels() + 2u * perLayer(); }
// Pixels of clean glass and mirrors | pixels whose way did not fit: for the general path
uint chainList() { return jobList() + 13u * uint(F.Adapt3.x); }
uint overflowList() { return chainList() + perLayer(); }
// What the threads of the general path found when each is a sample: 16 numbers (diffuse, specular, emitted, sun)
uint oneResults() { return overflowList() + perLayer(); }
// Waves: bounces whose material a ray tracing pass brings and a compute pass shades. Two lists of records (in, out), light that needs materials (which),
// results of a pixel (first, -1 none), and the results: light, distance of the first hit, emission, next of the pixel + 1 and channel, -, -
uint waveCap() { return uint(F.Adapt3.z); }
int waveIndex() { return (Batch.w >> 18) & 3; }
bool waveLast() { return waveIndex() + 1 >= int(F.Adapt3.w); }
uint waveList(int k) { return oneResults() + uint(F.Adapt3.y) * 16u + (uint(k) & 1u) * waveCap(); }
uint waveJobs() { return waveList(0) + 2u * waveCap(); }
uint waveHeads() { return waveJobs() + waveCap(); }
uint waveResult(uint i) { return waveHeads() + perLayer() + i * 8u; }
uint moreRecords() { return uint(Batch.w & 0xFFFF) * perLayer(); }
int moreSamples(ivec2 px) { return F.Adapt.y > 0.0 ? int(QI[moreList() + uint(px.y) * uint(F.Size.x) + uint(px.x)] & 3u) : 0; }
// Ways through clean glass and mirrors. One per pixel (VB.behind - 1): O direction it arrives with, D and TP tint, Path bits, Cones cone, Info first
// place it could have gone another way + 1. Those: O, D the other way, TP what it carries (halves), Hit probability, Path bits, Cones cone, Info next + 1
uint chainRecords() { return moreRecords() + uint(F.Adapt2.x); }
uint packPair(float a, float b) { return packHalf2x16(min(vec2(a, b), vec2(65000.0))); }
bool keepJob(uint kind, vec3 o, vec3 d, float tmax, vec3 D, vec3 S, int inst, int prim, vec2 bary, inout uint head) {
	uint slot = atomicAdd(QCmd[4].w, 1u);
	if (slot >= uint(F.Adapt3.x)) return false;
	uint a = jobList() + slot * 13u;
	D = ditherHalf(D); S = ditherHalf(S);
	QI[a] = head; QI[a + 1u] = kind;
	QI[a + 2u] = floatBitsToUint(o.x); QI[a + 3u] = floatBitsToUint(o.y); QI[a + 4u] = floatBitsToUint(o.z);
	QI[a + 5u] = packDir(d); QI[a + 6u] = floatBitsToUint(tmax);
	QI[a + 7u] = packPair(D.x, D.y); QI[a + 8u] = packPair(D.z, S.x); QI[a + 9u] = packPair(S.y, S.z);
	QI[a + 10u] = uint(inst); QI[a + 11u] = uint(prim); QI[a + 12u] = packUnorm2x16(bary);
	head = slot + 1u;
	return true;
}
// Whose a record is
void recordOwner(uint at, out ivec2 px, out int smp, out bool second) {
	uint inLayer = at % perLayer();
	smp = Batch.x + int(at / perLayer());
	second = false;
	if (at >= moreRecords()) {
		uint own = QI[morePixels() + at - moreRecords()];
		inLayer = own & 0xFFFFFFFu;
		second = (own >> 31) != 0u;
		smp = second || noLayers() ? Batch.x + int((own >> 28) & 7u) : Batch.y + int(own >> 28);
	}
	px = ivec2(inLayer % uint(F.Size.x), inLayer / uint(F.Size.x));
}
// What is left of a path: to the next wave, or to the passes that follow it to its end
void pushPath(uint at, int wave) {
	if (wave < int(F.Adapt3.w)) {
		uint args = (wave & 1) == 0 ? 9u : 11u, slot = atomicAdd(QCmd[args].x, 1u);
		if (slot < waveCap()) { QI[waveList(wave) + slot] = at; atomicMax(QCmd[args + 1u].x, (slot + 32u) / 32u); return; }
	}
	QI[atomicAdd(QCmd[0].x, 1u)] = at;
}
uint recordOf(ivec2 px, int layer) {
	if (layer >= Batch.y) return moreRecords() + (QI[moreList() + uint(px.y) * uint(F.Size.x) + uint(px.x)] >> 2) + uint(layer - Batch.y);
	return (uint(layer) * uint(F.Size.y) + uint(px.y)) * uint(F.Size.x) + uint(px.x);
}
// How many paths more this pixel takes. Only what the frames before this one left is looked at: the number does not
// depend on the samples it is for, so their average has no bias. With weight a = 1 / length in the history, what this
// frame adds to the error is (a s)^2 / n; for so many paths in all, the least is with n proportional to a s (Neyman)
int chooseMore(ivec2 px, vec4 motion, vec2 albedo) {
	uint pix = uint(px.y) * uint(F.Size.x) + uint(px.x), n = 0u, first = 0u;
	if (motion.w > 0.0) {
		float more = F.Adapt.y;
		ivec2 o = ivec2(floor(vec2(px) + 0.5 + motion.xy * F.Size.xy));
		if (F.Adapt.w > 0.5 && all(greaterThanEqual(o, ivec2(0))) && all(lessThan(o, ivec2(F.Size.xy)))) {
			int prev = 1 - (F.Counts.w & 1);
			vec4 book = imageLoad(uImg[IMG_BOOK0 + prev], o);
			if (book.x > 0.0 && floor(book.x / 128.0) + 16.0 * floor(book.y / 128.0) + 1.0 == motion.w) {
				vec2 a = 1.0 / max(mod(book.xy, 128.0), vec2(1.0));
				vec4 st = imageLoad(uImg[IMG_STAT0 + prev], o);
				vec2 sd = sqrt(max(vec2(st.y - st.x * st.x, st.w - st.z * st.z), vec2(0.0)));
				more = clamp(F.Adapt.x * length(a * sd * min(albedo, vec2(1.0))) - float(F.Quality.y), 0.0, F.Adapt.y);
			}
		}
		// (the threads that run together take as many: they end together)
#ifdef NO_TRACE
		more = subgroupAdd(more) / float(subgroupAdd(1));
#endif
		n = uint(more + float(hashU(uint(px.x >> 3) * 2654435769u + uint(px.y >> 2) * 3266489917u + uint(F.Adapt.z) * 40503u) >> 8) / 16777216.0);
	}
	if (n > 0u) {
		atomicAdd(QCmd[2].w, n);
		first = atomicAdd(QCmd[3].w, n);
		if (first + n > uint(F.Adapt2.x)) n = 0u;
		else {
			atomicMax(QCmd[3].x, (first + n + 31u) / 32u);
			for (uint k = 0u; k < n; k++) { PR[moreRecords() + first + k].Info = 0u; QI[morePixels() + first + k] = pix | (k << 28); }
		}
	}
	QI[moreList() + pix] = (first << 2) | n;
	return int(n);
}
)GLSL";

	// Bounces of every pixel, inline: those that leave the scene or end in what the radiance cache knows need no
	// material at all. In a pass of its own a million of them costs a fraction of a millisecond; inside the path,
	// several (every trace call saves and restores it, and its threads come back scattered)
	inline const char* kBounce = R"GLSL(
#if defined(MORE) || defined(WAVE)
layout(local_size_x = 32) in;
#else
layout(local_size_x = 8, local_size_y = 4) in;
#endif
void body() {
#ifdef WAVE
	uint listArgs = (waveIndex() & 1) == 0 ? 9u : 11u;
	if (gl_GlobalInvocationID.x >= min(QCmd[listArgs].x, waveCap())) return;
	if (VB[perLayer() + gl_GlobalInvocationID.x].t < 0.0) return;   // the loop has it
	uint at = QI[waveList(waveIndex()) + gl_GlobalInvocationID.x];
	ivec2 px = ivec2(at, 2);
#elif defined(MORE)
	if (gl_GlobalInvocationID.x >= min(QCmd[3].w, uint(F.Adapt2.x))) return;
	uint at = moreRecords() + gl_GlobalInvocationID.x;
	ivec2 px = ivec2(QI[morePixels() + gl_GlobalInvocationID.x] & 0xFFFFFFFu, 1);
#else
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	uint at = recordOf(px, int(gl_GlobalInvocationID.z));
#endif
	PathRec r = PR[at];
	if ((r.Info & REC_VALID) == 0u) return;
#ifdef MORE
	if (r.Hit >= 0.0) return;   // traced already
#endif
	uint flags = r.Path & 255u;
	vec3 o = r.O, d = unpackDir(r.D);
	vec4 tp = vec4(unpackHalf2x16(r.TP.x), unpackHalf2x16(r.TP.y));
	rayQueryEXT q;
	rayQueryInitializeEXT(q, uScene, gl_RayFlagsNoneEXT, MASK_RADIANCE, o, 0.0, d, 1e7);
	bool plain = true;
	uint tq = TNOW();
	while (rayQueryProceedEXT(q)) { plain = false; break; }
	TADD(1, tq);
	float t = 1e7;
	vec3 k = vec3(0.0);
	bool done = false;
	if (plain) {
		if (rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
			done = true;
			if ((flags & SUPPRESS) == 0u) {
				vec3 c = envSky(d, 0.0) * F.EnvDist.w;
				float w = 1.0, lastPdf = tp.w;
				if ((flags & FOCUSED) != 0u && F.EnvDist.z > 0.0) w = causticLimit(c);
				if (lastPdf > 0.0 && F.EnvDist.z > 0.0) w *= powerHeuristic(lastPdf, envPdf(d) * categoryOf(((r.Info >> 10) & 15u) + 1u));
				k = clampLuma(safe(tp.rgb * c * (F.EnvDist.z > 0.0 ? w * recShare(r.Info) : w)), F.Params.x);
			}
		}
		else {
			t = rayQueryGetIntersectionTEXT(q, true);
			if ((F.Quality.z & FLAG_CACHE) != 0 && (flags & (SCATTERED | SUPPRESS)) == SCATTERED) {
				int inst = rayQueryGetIntersectionInstanceCustomIndexEXT(q, true), level;
				if (mod(I[inst].Pad, 2.0) < 0.5 && t > cacheVoxel(o, level)) {
					vec3 p0, p1, p2, L;
					emissiveTriangle(I[inst], rayQueryGetIntersectionPrimitiveIndexEXT(q, true), p0, p1, p2);
					vec3 n = normalize(cross(p1 - p0, p2 - p0));
					if (dot(n, d) > 0.0) n = -n;
					gPixelSeed = hashU(uint(px.x) + uint(px.y) * 65537u);
					gIndex = uint(F.Accum.x + Batch.x + int(gl_GlobalInvocationID.z));
					gDim = r.Info & 0x3FFu;
					vec3 P = o + d * t;
					if (cacheGet(cacheJitter(P, n), n, L)) { done = true; k = safe(tp.rgb * L); if (((r.Info >> 10) & 15u) > 0u) k = clampLuma(k, F.Params.x); atomicAdd(QCmd[6].w, 1u); }
				}
			}
		}
	}
	if (done) { PR[at].O = k; PR[at].TP.x = 0u; PR[at].Hit = (flags & 64u) != 0u ? 0.0 : min(t, 1000.0); PR[at].Info = REC_DONE; return; }
	PR[at].Hit = plain ? t * 1.0001 + 1e-5 : 1e7;
#ifdef WAVE
	pushPath(at, waveIndex() + 1);
#else
	pushPath(at, 0);
#endif
}
void main() {
	uint t0 = TNOW();
	body();
#ifdef PT_CLOCK
	TADD(0, t0);
	tickFlush(112, gl_GlobalInvocationID.x + gl_GlobalInvocationID.y * 8191u);
#endif
}
)GLSL";

	// What is seen through every pixel
	inline const char* kRaygenVisible = R"GLSL(
void body() {
	ivec2 px = ivec2(gl_LaunchIDEXT.xy);
	gPx = uvec2(px);
	pathSeed(px, Batch.x, false);
	gDim = 0u;
	vec3 o, d;
	vec4 u0 = rnd4();
	cameraRay(vec2(px) + 0.5 + (F.Accum.z != 0 ? u0.xy - 0.5 : F.Jitter.xy), u0, o, d);
	vec2 c = unpackHalf2x16(packHalf2x16(vec2(F.PixelCone.x, F.PixelCone.y * 1000.0)));
	trace(o, d, RAY_CAMERA, c.x, c.y * 0.001, true, false);
	uint at = recordOf(px, 0);
	VB[at].behind = 0u;
	if (payload.t < 0.0) { VB[at].t = -1.0; return; }
	float rough = unpackHalf2x16(payload.d[2]).x, metallic = unpackHalf2x16(payload.d[1]).y, sss = unpackHalf2x16(payload.d[8]).y, trans = unpackHalf2x16(payload.d[11]).y, coat = unpackHalf2x16(payload.d[12]).y, translucent = unpackHalf2x16(payload.d[10]).y, sheen = unpackUnorm4x8(payload.d[14]).a;
	bool volume = ((payload.d[20] | payload.d[21] | payload.d[22] | payload.d[23]) & 0x7FFF7FFFu) != 0u || (payload.d[24] & 0x7FFFu) != 0u;
	bool mirror = (F.Quality.z & FLAG_THROUGH) != 0 && metallic > 0.95 && rough < 0.1 && coat <= 0.0 && sheen <= 0.0;
	if (trans > 0.0 || sss > 0.0 || volume || mirror) {
		VB[at].t = -2.0;
		if (F.Adapt2.w > 0.0 && (F.Quality.z & FLAG_THROUGH) != 0 && rough < 0.045 && coat <= 0.0 && sheen <= 0.0 && (trans > 0.95 || mirror) && sss <= 0.0 && !volume) QI[chainList() + atomicAdd(QCmd[5].x, 1u)] = at;
		else {
			if ((F.Quality.z & FLAG_THROUGH) != 0 && rough < 0.045 && coat <= 0.0 && sheen <= 0.0 && (trans > 0.95 || mirror) && sss <= 0.0 && !volume) atomicAdd(QCmd[0].w, 2u);
			uint slot = atomicAdd(QCmd[1].x, 1u);
			QI[complexList() + slot] = at;
			VB[at].prim = int(slot);
			if (F.Adapt2.z > 0.5) QI[moreHeads() + at] = 0xFFFFFFFFu;
			if (F.Adapt3.w > 0.0) QI[waveHeads() + at] = 0xFFFFFFFFu;
		}
		return;
	}
	Visible v;
	v.P = o + d * payload.t;
	v.t = payload.t; v.inst = payload.inst; v.prim = payload.prim; v.bary = payload.bary;
	for (int i = 0; i < 7; i++) v.d[i] = payload.d[i];
	for (int i = 0; i < 4; i++) v.d[7 + i] = payload.d[13 + i];
	for (int i = 0; i < 3; i++) v.d[11 + i] = payload.d[17 + i];
	v.d[14] = packHalf2x16(vec2(coat, translucent));
	v.behind = 0u;
	VB[at] = v;
}
void main() {
	uint t0 = TNOW();
	body();
#ifdef PT_CLOCK
	TADD(0, t0);
	tickFlush(32, gl_LaunchIDEXT.x + gl_LaunchIDEXT.y * 8191u);
#endif
}
)GLSL";

	// Clean glass and mirrors seen directly: the way to what is behind them is the same for all the samples of the pixel. It is followed
	// once; the surface at its end is then one more for the pass that shades the plain ones. What else the light could have done at
	// every surface on the way is kept too: each sample takes one of those ways (what the general path calls the second path).
	// Anything that is not exactly that (rough, subsurface, volumes, light on the way) is left to the general path
	inline const char* kRaygenChain = R"GLSL(
void body() {
	uint at = QI[chainList() + gl_LaunchIDEXT.x];
	ivec2 px = ivec2(at % uint(F.Size.x), at / uint(F.Size.x));
	gPx = uvec2(px);
	pathSeed(px, 0, false);
	gDim = 0u;
	vec3 o, d;
	vec4 u0 = rnd4();
	cameraRay(vec2(px) + 0.5 + F.Jitter.xy, u0, o, d);
	vec3 firstO = o, firstD = d, T = vec3(1.0);
	uint bits = RAY_CAMERA, cones = packHalf2x16(vec2(F.PixelCone.x, F.PixelCone.y * 1000.0)), branches = 0u, lastInst = 0u;
	float throughDist = 0.0, throughRest = 0.0, throughBend = 0.0, throughId = 0.0, keep = 1.0;
	int guideImg = (F.Counts.w & 1) == 0 ? IMG_GUIDE0 : IMG_GUIDE1;
	for (int seg = 0; seg < 18; seg++) {
		vec2 c = unpackHalf2x16(cones);
		trace(o, d, bits, c.x, c.y * 0.001, seg == 0, false);
		pathSeed(px, 0, false);
		if (payload.t < 0.0) {
			if (seg == 0) return;
			break;
		}
		Surf s = unpackSurface(payload, o, d);
		bool through = (bits >> 28) < 8u && ((bits >> 20) & 15u) < 8u && lookThrough(s);
		c.x += c.y * 0.001 * payload.t;
		cones = packHalf2x16(c);
		bool volume = max3(s.volA + s.volS + s.volE) > 0.0;
		if (through && (!s.mirror || max3(s.diffuse) > 0.0 || volume || max3(s.emission) > 0.0 || s.sssWeight > 0.0)) return;
		if (!through && (s.trans > 0.0 || s.sssWeight > 0.0 || volume || (s.metallic > 0.95 && s.rough < 0.1 && s.coat <= 0.0 && s.sheen <= 0.0))) return;
		if (seg > F.Quality.x + 18) return;
		float nv = clamp(dot(s.N, s.V), 0.0, 1.0);
		// What the filter needs (see the general path; the last surface stays)
		{
			vec3 tint = max(T, vec3(0.02));
			vec3 dAlb = s.diffuse, sAlb = envBRDF(s.F0, s.f90, s.rough, nv) + vec3(s.coat * 0.05) + s.sheen * s.sheenTint * 0.1;
			bool behind = throughDist > 0.0;
			float rest = throughRest + payload.t, seemDist = throughDist + rest / (1.0 + 2.0 * throughBend * rest);
			imageStore(uImg[IMG_DALB], px, vec4(max(dAlb * tint, vec3(0.02)), 0.0));
			imageStore(uImg[IMG_SALB], px, vec4(1.0, 1.0, 1.0, s.rough));
			imageStore(uImg[guideImg], px, !behind ? makeGuide(s.N, 0.12, distance(s.P, F.CamPos.xyz), I[s.inst].Identity)
				: makeGuide(s.N, through ? 0.12 : max(s.rough, 0.12), seemDist, mod(throughId * 31.0 + I[s.inst].Identity, 1000000.0) + 1.25));
			uvec3 idx = I[s.inst].Indices.i[s.prim];
			VertexRef pv = I[s.inst].PrevVertices;
			vec2 b = unpackUnorm2x16(payload.bary);
			vec3 prev = pv.v[idx.x].P * (1.0 - b.x - b.y) + pv.v[idx.y].P * b.x + pv.v[idx.z].P * b.y;
			prev = (I[s.inst].PrevModel * vec4(prev, 1.0)).xyz;
			vec3 now = s.P;
			if (behind) {
				now = firstO + firstD * seemDist;
				prev = (bits & RAY_TRANSMISSION) != 0u ? now + prev - s.P : now;
			}
			vec4 pc = F.PrevViewProj * vec4(prev, 1.0), cc = F.ViewProj * vec4(now, 1.0);
			imageStore(uImg[IMG_MOTION], px, vec4(pc.xy / pc.w * 0.5 - cc.xy / cc.w * 0.5, distance(prev, F.PrevCamPos.xyz), identityHash(!behind ? I[s.inst].Identity : mod(throughId * 31.0 + I[s.inst].Identity, 1000000.0) + 1.25)));
		}
		if (causticsOn()) causticSeen(s);
		if (!through) {
			Visible v;
			v.P = s.P;
			v.t = payload.t; v.inst = payload.inst; v.prim = payload.prim; v.bary = payload.bary;
			for (int i = 0; i < 7; i++) v.d[i] = payload.d[i];
			for (int i = 0; i < 4; i++) v.d[7 + i] = payload.d[13 + i];
			for (int i = 0; i < 3; i++) v.d[11 + i] = payload.d[17 + i];
			v.d[14] = packHalf2x16(vec2(s.coat, s.translucent));
			v.behind = 0u;
			VB[at] = v;
			VB[at].t = -2.0;
			lastInst = 1u;
			break;
		}
		lobeProbabilities(s);
		float major = luma(specularF(s, nv));
		bool reflection = major > 0.5 || s.trans < 0.5, both = s.trans > 0.5 && major < 0.999;
		if (both) {
			float minor = min(major, 1.0 - major), leave = minor / (minor + 0.05);
			Surf q = s;
			onlyLobe(q, !reflection);
			Sample sm = sampleBsdf(q, vec4(0.5));
			if (sm.ok) {
				uint slot = atomicAdd(QCmd[0].w, 1u);
				if (slot >= uint(F.Adapt2.w)) return;
				bool across = sm.lobe == LOBE_TRANSMIT;
				uint b = across ? (bits & 0xFFFFFF00u) | RAY_TRANSMISSION | RAY_SINGULAR : (bits & 0xFFFFFF00u) | RAY_REFLECTION | RAY_SINGULAR;
				if (across) { if ((b >> 28) < 15u) b += 1u << 28; } else if (((b >> 20) & 15u) < 15u) b += 1u << 20;
				PathRec r = makeRec(offsetRay(s.P, across ? -s.Ng : s.Ng), sm.L, 0u, b, T * sm.weight, 0.0, 1.0, unpackHalf2x16(cones), 0u);
				r.Info = branches;
				r.Hit = keep * leave;
				PR[chainRecords() + slot] = r;
				branches = slot + 1u;
			}
			keep *= 1.0 - leave;
		}
		onlyLobe(s, reflection);
		Sample sm = sampleBsdf(s, vec4(0.5));
		if (!sm.ok) {
			// The light of this way ends here: black, whatever the samples
			T = vec3(0.0);
			payload.t = -1.0;
			break;
		}
		if (throughDist > 0.0) throughRest += payload.t;
		else {
			throughDist = payload.t;
			uvec3 idx = I[s.inst].Indices.i[s.prim];
			Vertex a = I[s.inst].Vertices.v[idx.x], b = I[s.inst].Vertices.v[idx.y];
			vec3 edge = (I[s.inst].Model * vec4(a.P - b.P, 0.0)).xyz;
			throughBend = length(normalize(a.N) - normalize(b.N)) / max(length(edge), 1e-5);
		}
		throughId = mod(throughId * 31.0 + I[s.inst].Identity, 1000000.0);
		bool across = sm.lobe == LOBE_TRANSMIT;
		T *= sm.weight;
		o = offsetRay(s.P, across ? -s.Ng : s.Ng);
		d = sm.L;
		if (across) { bits = (bits & 0xFFFFFF00u) | RAY_TRANSMISSION | RAY_SINGULAR; if ((bits >> 28) < 15u) bits += 1u << 28; }
		else { bits = (bits & 0xFFFFFF00u) | RAY_REFLECTION | RAY_SINGULAR; if (((bits >> 20) & 15u) < 15u) bits += 1u << 20; }
		if (max3(T) < 1e-5) { T = vec3(0.0); payload.t = -1.0; break; }
	}
	if (lastInst == 0u && payload.t >= 0.0) return;
	uint slot = atomicAdd(QCmd[0].w, 1u);
	if (slot >= uint(F.Adapt2.w)) return;
	PathRec r;
	r.O = d; r.D = floatBitsToUint(T.x); r.TP = uvec2(floatBitsToUint(T.y), floatBitsToUint(T.z)); r.Path = bits; r.Info = branches; r.Cones = cones; r.Hit = 0.0;
	PR[chainRecords() + slot] = r;
	VB[at].behind = slot + 1u;
	VB[at].t = lastInst != 0u ? payload.t : -1.0;
}
void main() {
	body();
	uint at = QI[chainList() + gl_LaunchIDEXT.x];
	if (VB[at].behind == 0u) {
		uint slot = atomicAdd(QCmd[1].x, 1u);
		QI[complexList() + slot] = at;
		VB[at].prim = int(slot);
		if (F.Adapt2.z > 0.5) QI[moreHeads() + at] = 0xFFFFFFFFu;
		if (F.Adapt3.w > 0.0) QI[waveHeads() + at] = 0xFFFFFFFFu;
	}
}
)GLSL";

	// Every sample of a plain visible surface: its light and where its path goes. In compute, with shadow rays inline:
	// nothing is saved and restored around them
	inline const char* kShade = R"GLSL(
layout(local_size_x = 8, local_size_y = 8) in;
void put(int img, ivec2 px, vec4 v) { imageStore(uImg[img], px, Batch.x == 0 ? v : imageLoad(uImg[img], px) + v); }
void body() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	uint at = recordOf(px, 0);
	int guideImg = (F.Counts.w & 1) == 0 ? IMG_GUIDE0 : IMG_GUIDE1;
	Visible v = VB[at];
	if (v.t < -1.5) return;   // of the general path, that runs at the same time
	if (F.Adapt3.w > 0.0) QI[waveHeads() + at] = 0xFFFFFFFFu;
	// (variants: what is not used costs registers)
#ifdef PACKED
	const bool packed_ = true;
#else
	const bool packed_ = false;
#endif
	if (!packed_) for (int k = 0; k < Batch.y; k++) PR[recordOf(px, k)].Info = 0u;
#ifdef PACKED
	const bool adaptive = false;
#else
	bool adaptive = F.Adapt.y > 0.0;
#endif
	bool first = Batch.x == 0;
	int samples = Batch.y;
	// Behind clean glass or in a mirror (see the pass above)
	PathRec way;
	vec3 tint = vec3(1.0);
	uint wayBits = 0u;
#ifdef NOCHAIN
	const bool behind = false;
#else
	bool behind = v.behind != 0u;
#endif
	if (behind) { way = PR[chainRecords() + v.behind - 1u]; tint = vec3(uintBitsToFloat(way.D), uintBitsToFloat(way.TP.x), uintBitsToFloat(way.TP.y)); wayBits = way.Path & 0xFFFF0000u; }
	if (adaptive && v.t < 0.0) QI[moreList() + at] = 0u;
	if (adaptive && behind && v.t >= 0.0 && first) samples += chooseMore(px, imageLoad(uImg[IMG_MOTION], px), vec2(1.0));
	if (behind && first) {
		imageStore(uImg[IMG_DIFF], px, vec4(0.0));
		imageStore(uImg[IMG_SPEC], px, vec4(0.0));
		imageStore(uImg[IMG_EMIT], px, vec4(0.0));
		imageStore(uImg[IMG_SUN], px, vec4(0.0));
	}
	else if (v.t < 0.0 && first) {
		imageStore(uImg[IMG_DALB], px, vec4(0.02, 0.02, 0.02, 0.0));
		imageStore(uImg[IMG_SALB], px, vec4(0.02, 0.02, 0.02, 1.0));
		imageStore(uImg[guideImg], px, vec4(0.0, 0.0, 1e6, 0.0));
		imageStore(uImg[IMG_MOTION], px, vec4(0.0));
		imageStore(uImg[IMG_DIFF], px, vec4(0.0));
		imageStore(uImg[IMG_SPEC], px, vec4(0.0));
		imageStore(uImg[IMG_EMIT], px, vec4(0.0));
		imageStore(uImg[IMG_SUN], px, vec4(0.0));
	}
	if ((behind || packed_) && F.Adapt2.z > 0.5) QI[moreHeads() + at] = 0xFFFFFFFFu;
	uint otherSlots = 0u;
	if (behind) {
		// The other ways: every sample takes one, or none
		uint slots = atomicAdd(QCmd[3].w, uint(samples));
		if (slots + uint(samples) > uint(F.Adapt2.x)) { QI[overflowList() + atomicAdd(QCmd[6].x, 1u)] = at; return; }
		atomicMax(QCmd[3].x, (slots + uint(samples) + 31u) / 32u);
		otherSlots = slots;
		for (int k = 0; k < samples; k++) {
			uint slot = slots + uint(k);
			PR[moreRecords() + slot].Info = 0u;
			QI[morePixels() + slot] = at | (uint(8 | k) << 28);
			QI[moreNext() + slot] = QI[moreHeads() + at];
			QI[moreHeads() + at] = slot;
			pathSeed(px, Batch.x + k, true);
			gDim = 0u;
			vec4 u = rnd4();
			uint i = way.Info;
			float before = 0.0;
			for (int n = 0; i != 0u && n < 18; n++) {
				PathRec b = PR[chainRecords() + i - 1u];
				if (u.x < before + b.Hit) {
					vec3 T = vec3(unpackHalf2x16(b.TP.x), unpackHalf2x16(b.TP.y).x) / b.Hit;
					float q = clamp(max3(T) * 1.5, 0.05, 1.0);
					if (q < 1.0) { if (u.y > q) break; T /= q; }
					if (max3(T) < 1e-5) break;
					PathRec r = makeRec(b.O, vec3(0.0, 0.0, 1.0), 0u, ((b.Path >> 8) & 255u) | (b.Path & 0xFFFF0000u), T, -1.0, 1.0, unpackHalf2x16(b.Cones), gDim);
					r.D = b.D;
					PR[moreRecords() + slot] = r;
					break;
				}
				before += b.Hit;
				i = b.Info;
			}
		}
	}
	pathSeed(px, Batch.x, false);
	gDim = 0u;
	vec3 o, d;
	{
		vec4 u0 = rnd4();
		cameraRay(vec2(px) + 0.5 + (F.Accum.z != 0 ? u0.xy - 0.5 : F.Jitter.xy), u0, o, d);
	}
	float n = float(samples);
	if (v.t < 0.0) {
		if (behind) d = way.O;
		vec3 c = F.Background.a > 0.5 ? envSky(d, 0.0) : F.Background.rgb;
		float glow = F.Background.a > 0.5 ? max3(tint * c) * smoothstep(6.0, 16.0, max3(c)) : 0.0;
		put(IMG_EMIT, px, vec4(tint * c, glow) * n);
		if (first && !behind) {
			vec4 pc = F.PrevViewProj * vec4(d, 0.0), cc = F.ViewProj * vec4(d, 0.0);
			if (F.CamPos.w < 0.5 && pc.w > 0.0 && cc.w > 0.0) imageStore(uImg[IMG_MOTION], px, vec4(pc.xy / pc.w * 0.5 - cc.xy / cc.w * 0.5, 1e6, 0.0));
		}
		return;
	}
	if (behind) d = way.O;
	Surf s = unpackSurface(visiblePayload(v), o, d);
	s.P = v.P;
	lobeProbabilities(s);
	bool reuse = !behind && s.translucent < 0.01 && max3(s.diffuse) > 0.003 && (F.Quality.z & FLAG_REUSE) != 0;
	if (first && !behind) {
		float nv = clamp(dot(s.N, s.V), 0.0, 1.0);
		vec3 dAlb = s.diffuse, sAlb = envBRDF(s.F0, s.f90, s.rough, nv) + vec3(s.coat * 0.05) + s.sheen * s.sheenTint * 0.1;
		float kd = 0.0;
		if (reuse) {
			vec3 f = (1.0 - schlick(s.F0, s.f90, sqrt(clamp(0.5 + 0.5 * nv, 0.0, 1.0)))) * s.diffuse * (1.0 - s.translucent);
			if (s.coat > 0.0) f *= s.coatTint * (1.0 - s.coat * (s.coatF0 + (1.0 - s.coatF0) * pow5(1.0 - nv)));
			kd = luma(f) / luma(max(dAlb, vec3(0.02)));
		}
		imageStore(uImg[IMG_DALB], px, vec4(max(dAlb, vec3(0.02)), kd));
		imageStore(uImg[IMG_SALB], px, vec4(max(sAlb, vec3(0.02)), s.mirror ? 0.0 : s.rough));
		imageStore(uImg[guideImg], px, makeGuide(s.N, s.mirror ? 0.0 : s.rough, distance(s.P, F.CamPos.xyz), I[s.inst].Identity));
		uvec3 idx = I[s.inst].Indices.i[s.prim];
		VertexRef pv = I[s.inst].PrevVertices;
		vec2 b = unpackUnorm2x16(v.bary);
		vec3 prev = pv.v[idx.x].P * (1.0 - b.x - b.y) + pv.v[idx.y].P * b.x + pv.v[idx.z].P * b.y;
		prev = (I[s.inst].PrevModel * vec4(prev, 1.0)).xyz;
		vec4 pc = F.PrevViewProj * vec4(prev, 1.0), cc = F.ViewProj * vec4(s.P, 1.0);
		vec4 motion = vec4(pc.xy / pc.w * 0.5 - cc.xy / cc.w * 0.5, distance(prev, F.PrevCamPos.xyz), identityHash(I[s.inst].Identity));
		imageStore(uImg[IMG_MOTION], px, motion);
		if (adaptive) { samples += chooseMore(px, motion, vec2(luma(dAlb), luma(sAlb))); n = float(samples); }
	}
	vec4 sumD = vec4(0.0), sumS = vec4(0.0), sumP = vec4(0.0);
	vec3 cD, cS;
	gFocusing = false;
	uint tg = TNOW();
	gatherCaustics(s, cD, cS);
	TADD(10, tg);
	sumD.rgb = safe(cD) * n;
	sumS.rgb = safe(cS) * n;
	vec2 cone = unpackHalf2x16(packHalf2x16(vec2(F.PixelCone.x, F.PixelCone.y * 1000.0)));
	cone.x += cone.y * 0.001 * v.t;
	cone = behind ? unpackHalf2x16(way.Cones) : unpackHalf2x16(packHalf2x16(cone));
	bool apart = !behind && (F.Quality.z & FLAG_DIRECT) != 0;
	uint rest = 0u, kept = 0u, mine[8];
	int going = 0;
	bool full = false;
	vec4 farD = vec4(0.0), farS = vec4(0.0);   // what the first bounces bring
	if (samples > 1 && (F.Quality.z & FLAG_LIGHT_TREE) != 0 && F.Counts.y > 0) {
		gCutCount = min(int(F.Caustic2.z), 16);
		for (int i = 0; i < gCutCount; i++) gCut[i] = nodeImportance(i, s.P);
	}
	for (int k = 0; k < samples; k++) {
		pathSeed(px, Batch.x + k, false);
		gDim = 1u;
		vec4 u = rnd4();
		if (causticsOn() && !behind) causticSeen(s);
		Jobs J;
		J.n = 0;
		float category;
		gApart = apart;
		gUnshadowed = vec3(0.0);
		gReuse = reuse;
		uint td = TNOW();
		directLight(s, true, J, category);
		pickJob(J);
		TADD(5, td);
		if (apart) sumP += vec4(safe(gUnshadowed), 1.0);
		gApart = gReuse = false;
		uint tb = TNOW();
		Sample sm = sampleBsdf(s, u);
		TADD(6, tb);
		for (int i = 0; i < J.n; i++) {
			ShadowJob j = J.j[i];
			vec3 vis = vec3(1.0);
			vec3 so = offsetRay(s.P, dot(s.Ng, j.d) >= 0.0 ? s.Ng : -s.Ng);
			bool colored = false;
			if (j.tmax >= 0.0) {
				uint tv = TNOW();
				rayQueryEXT q;
				rayQueryInitializeEXT(q, uScene, gl_RayFlagsTerminateOnFirstHitEXT, MASK_SHADOW, so, 0.0, j.d, j.tmax);
				while (rayQueryProceedEXT(q)) colored = true;
				TADD(3, tv);
				if (rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionNoneEXT) continue;
			}
			bool textured = j.inst >= 0 && EL[I[j.inst].Light].Uniform < 0.5;
			if (colored || textured) {
				// Needs materials: for the passes that have them
				if (!keepJob((colored ? 1u : 0u) | (apart && j.inst < 0 && j.prim == 1 ? 2u : 0u), so, j.d, j.tmax, tint * j.D, tint * j.S, j.inst, j.prim, j.bary, kept)) rest |= 1u << (3 * k + i);
				continue;
			}
			if (j.inst >= 0) vis *= EL[I[j.inst].Light].Color;
			if (apart && j.inst < 0 && j.prim == 1) sumP.rgb += safe(j.D * vis); else sumD.rgb += safe(j.D * vis);
			sumS.rgb += safe(j.S * vis);
		}
		if (!sm.ok) continue;
		float share = reuse ? sm.spec : 1.0;
		vec2 cn = cone;
		uint flags, bits;
		float lastPdf;
		if (sm.lobe == LOBE_SPECULAR) {
			flags = CH_SPECULAR;
			lastPdf = sm.delta ? -1.0 : sm.pdf;
			bits = (RAY_REFLECTION | (sm.delta ? RAY_SINGULAR : RAY_GLOSSY)) + (1u << 20);
			if (!sm.delta) { if (s.rough > 0.25) flags |= SCATTERED; cn.y = max(cn.y, s.rough * s.rough * 500.0); }
		}
		else {
			flags = CH_DIFFUSE | SCATTERED;
			lastPdf = sm.pdf;
			bits = (RAY_DIFFUSE | (sm.lobe == LOBE_TRANSLUCENT ? RAY_TRANSMISSION : RAY_REFLECTION)) + (1u << 16);
			cn.y = max(cn.y, 250.0);
		}
		bits += 1u << 8;
		bits += wayBits;
		vec3 T = tint * sm.weight;
		float q = clamp(max3(T) * 1.5, 0.05, 1.0);
		if (q < 1.0) { if (rnd4().x > q) continue; T /= q; }
		if (max3(T) < 1e-5) continue;
		vec3 bo = offsetRay(s.P, sm.lobe == LOBE_TRANSLUCENT ? -s.Ng : s.Ng);
		if (!packed_) { PR[recordOf(px, k)] = makeRec(bo, sm.L, flags, bits, T, lastPdf, share, cn, gDim); continue; }
		// The bounce, here (see kBounce): most end in the sky or in what the cache knows, and leave nothing to write
		vec3 bd = unpackDir(packDir(sm.L)), found = vec3(0.0);   // (the direction the passes after this one will have)
		float bt = 1e7;
		bool plain = true, ended = false;
		{
			rayQueryEXT q;
			rayQueryInitializeEXT(q, uScene, gl_RayFlagsNoneEXT, MASK_RADIANCE, bo, 0.0, bd, 1e7);
			while (rayQueryProceedEXT(q)) { plain = false; break; }
			if (plain && rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
				ended = true;
				vec3 c = envSky(bd, 0.0) * F.EnvDist.w;
				float w = 1.0;
				if (lastPdf > 0.0 && F.EnvDist.z > 0.0) w *= powerHeuristic(lastPdf, envPdf(bd) * categoryOf(1u));
				found = clampLuma(safe(T * c * (F.EnvDist.z > 0.0 ? w * share : w)), F.Params.x);
			}
			else if (plain) {
				bt = rayQueryGetIntersectionTEXT(q, true);
				int inst = rayQueryGetIntersectionInstanceCustomIndexEXT(q, true), level;
				if ((F.Quality.z & FLAG_CACHE) != 0 && (flags & SCATTERED) != 0u && mod(I[inst].Pad, 2.0) < 0.5 && bt > cacheVoxel(bo, level)) {
					vec3 p0, p1, p2, L;
					emissiveTriangle(I[inst], rayQueryGetIntersectionPrimitiveIndexEXT(q, true), p0, p1, p2);
					vec3 bn = normalize(cross(p1 - p0, p2 - p0));
					if (dot(bn, bd) > 0.0) bn = -bn;
					if (cacheGet(cacheJitter(bo + bd * bt, bn), bn, L)) { ended = true; found = safe(T * L); atomicAdd(QCmd[6].w, 1u); }
				}
			}
		}
		if (ended) {
			if ((flags & CH_DIFFUSE) != 0u) farD += vec4(found, min(bt, 1000.0)); else farS += vec4(found, min(bt, 1000.0));
			continue;
		}
		uint slot = atomicAdd(QCmd[3].w, 1u);
		if (slot >= uint(F.Adapt2.x)) { full = true; break; }
		atomicMax(QCmd[3].x, (slot + 32u) / 32u);
		PathRec go = makeRec(bo, sm.L, flags, bits, T, lastPdf, share, cn, gDim);
		go.Hit = plain ? bt * 1.0001 + 1e-5 : 1e7;
		PR[moreRecords() + slot] = go;
		QI[morePixels() + slot] = at | (uint(k) << 28);
		QI[moreNext() + slot] = QI[moreHeads() + at];
		QI[moreHeads() + at] = slot;
		mine[going] = slot;
		going++;
	}
	if (full) {
		// No room: nothing of this pixel was said yet. The general path does all of it
		for (int i = 0; i < going; i++) PR[moreRecords() + mine[i]].Info = 0u;
		if (behind) for (int i = 0; i < samples; i++) PR[moreRecords() + otherSlots + uint(i)].Info = 0u;
		QI[overflowList() + atomicAdd(QCmd[6].x, 1u)] = at;
		return;
	}
	for (int i = 0; i < going; i++) pushPath(moreRecords() + mine[i], 0);
	put(IMG_DIFF, px, vec4(sumD.rgb * tint, sumD.a) + farD);
	put(IMG_SPEC, px, vec4(sumS.rgb * tint, sumS.a) + farS);
	put(IMG_SUN, px, sumP);
	vec3 e = safe(tint * s.emission);
	put(IMG_EMIT, px, vec4(e, max3(e)) * n);
	if (kept != 0u) {
		uint slot = jobPixels() + 2u * atomicAdd(QCmd[4].x, 1u);
		QI[slot] = at;
		QI[slot + 1u] = kept;
	}
	if (rest != 0u) {
		uint slot = restList() + 2u * atomicAdd(QCmd[2].x, 1u);
		QI[slot] = at;
		QI[slot + 1u] = rest;
	}
}
void main() {
	uint t0 = TNOW();
	body();
#ifdef PT_CLOCK
	TADD(0, t0);
	tickFlush(96, gl_GlobalInvocationID.x + gl_GlobalInvocationID.y * 8191u);
#endif
}
)GLSL";

	// Shadow rays of the pass above that cross glass or alpha, or that see textured emission: they need the materials
	inline const char* kRaygenRest = R"GLSL(
void body() {
	uint slot = restList() + 2u * gl_LaunchIDEXT.x, at = QI[slot], rest = QI[slot + 1u];
	ivec2 px = ivec2(at % uint(F.Size.x), at / uint(F.Size.x));
	gPx = uvec2(px);
	pathSeed(px, Batch.x, false);
	gDim = 0u;
	vec3 o, d;
	{
		vec4 u0 = rnd4();
		cameraRay(vec2(px) + 0.5 + (F.Accum.z != 0 ? u0.xy - 0.5 : F.Jitter.xy), u0, o, d);
	}
	uint behind = VB[at].behind;
	bool apart = behind == 0u && (F.Quality.z & FLAG_DIRECT) != 0;
	vec3 tint = vec3(1.0);
	if (behind != 0u) { PathRec way = PR[chainRecords() + behind - 1u]; d = way.O; tint = vec3(uintBitsToFloat(way.D), uintBitsToFloat(way.TP.x), uintBitsToFloat(way.TP.y)); }
	vec3 sumD = vec3(0.0), sumS = vec3(0.0), sumP = vec3(0.0);
	for (int k = 0; rest >> (3 * k) != 0u; k++) {
		uint which = (rest >> (3 * k)) & 7u;
		if (which == 0u) continue;
		Surf s = unpackSurface(visiblePayload(VB[at]), o, d);
		s.P = VB[at].P;
		lobeProbabilities(s);
		vec3 P = s.P, Ng = s.Ng, nD, nS;
		pathSeed(px, Batch.x + k, false);
		gDim = 1u;
		rnd4();
		Jobs J;
		J.n = 0;
		float category;
		gFocusing = false;
		gApart = apart;
		gUnshadowed = vec3(0.0);
		gReuse = behind == 0u && s.translucent < 0.01 && max3(s.diffuse) > 0.003 && (F.Quality.z & FLAG_REUSE) != 0;
		directLight(s, true, J, category);
		pickJob(J);
		gApart = gReuse = false;
		int m = 0;
		for (int i = 0; i < J.n; i++) if ((which & (1u << i)) != 0u) { J.j[m] = J.j[i]; m++; }
		J.n = m;
		gSeparate = apart;
		traceJobs(J, P, Ng, nD, nS);
		gSeparate = false;
		sumP += safe(gSunLight); sumD += safe(tint * nD); sumS += safe(tint * nS);
	}
	if (max3(sumP) > 0.0) addImage(IMG_SUN, px, vec4(sumP, 0.0));
	if (max3(sumD) > 0.0) addImage(IMG_DIFF, px, vec4(sumD, 0.0));
	if (max3(sumS) > 0.0) addImage(IMG_SPEC, px, vec4(sumS, 0.0));
}
void main() {
	uint t0 = TNOW();
	body();
#ifdef PT_CLOCK
	TADD(0, t0);
	tickFlush(80, gl_LaunchIDEXT.x);
#endif
}
)GLSL";

	// Light that was chosen for the visible surfaces and needs materials: shadows that cross glass or alpha, emission with textures
	inline const char* kRaygenJobs = R"GLSL(
void main() {
	uint entry = jobPixels() + 2u * gl_LaunchIDEXT.x, at = QI[entry], i = QI[entry + 1u];
	ivec2 px = ivec2(at % uint(F.Size.x), at / uint(F.Size.x));
	gPx = uvec2(px);
	pathSeed(px, Batch.x, false);
	vec3 sumD = vec3(0.0), sumS = vec3(0.0), sumP = vec3(0.0);
	for (int n = 0; i != 0u && n < 40; n++) {
		uint a = jobList() + (i - 1u) * 13u;
		i = QI[a];
		uint kind = QI[a + 1u];
		vec3 vis = vec3(1.0);
		if ((kind & 1u) != 0u) {
			shadow.T = vec3(1.0);
			shadow.hit = 1;
			shadow.seed = hashCombine(gPixelSeed, uint(n) * 7919u + gIndex * 64u);
			traceRayEXT(uScene, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsSkipClosestHitShaderEXT, MASK_SHADOW, 1, 2, 1,
				vec3(uintBitsToFloat(QI[a + 2u]), uintBitsToFloat(QI[a + 3u]), uintBitsToFloat(QI[a + 4u])), 0.0, unpackDir(QI[a + 5u]), uintBitsToFloat(QI[a + 6u]), 1);
			if (shadow.hit != 0) continue;
			vis = shadow.T;
		}
		int inst = int(QI[a + 10u]);
		if (inst >= 0) {
			EmissiveLight el = EL[I[inst].Light];
			if (el.Uniform > 0.5) vis *= el.Color;
			else {
				query.inst = inst; query.prim = int(QI[a + 11u]); query.bary = unpackUnorm2x16(QI[a + 12u]); query.cone = 0.01;
				query.from = vec3(uintBitsToFloat(QI[a + 2u]), uintBitsToFloat(QI[a + 3u]), uintBitsToFloat(QI[a + 4u])); query.value = vec3(0.0);
				executeCallableEXT(I[inst].Group, 2);
				vis *= query.value;
			}
		}
		vec2 p = unpackHalf2x16(QI[a + 7u]), q = unpackHalf2x16(QI[a + 8u]), r = unpackHalf2x16(QI[a + 9u]);
		vec3 D = safe(vec3(p, q.x) * vis);
		if ((kind & 2u) != 0u) sumP += D; else sumD += D;
		sumS += safe(vec3(q.y, r) * vis);
	}
	if (max3(sumP) > 0.0) addImage(IMG_SUN, px, vec4(sumP, 0.0));
	if (max3(sumD) > 0.0) addImage(IMG_DIFF, px, vec4(sumD, 0.0));
	if (max3(sumS) > 0.0) addImage(IMG_SPEC, px, vec4(sumS, 0.0));
}
)GLSL";

	// Few pixels in the general path: a thread per sample and path, not per pixel (its paths are long, one after another they take as long as
	// everything else, with the GPU waiting). Many: there is enough to do anyway
	inline const char* kSplitArgs = R"GLSL(
layout(local_size_x = 1) in;
void main() {
	uint count = QCmd[1].x, threads = count * uint(Batch.y) * 2u;
	bool one = count > 0u && threads <= uint(F.Adapt3.y) && F.Adapt.y <= 0.0;
	QCmd[7] = uvec4(one ? 0u : count, 1u, 1u, 0u);
	QCmd[8] = uvec4(one ? count : 0u, uint(Batch.y), 2u, 0u);
}
)GLSL";

	// A bounce of a path: where it lands and its material, nothing else (the threads that run the same material, together)
	inline const char* kRaygenHit = R"GLSL(
void main() {
	uint slot = gl_LaunchIDEXT.x;
	if (slot >= waveCap()) return;
	if (slot == 0u && waveIndex() == 0) QCmd[14].w = gl_LaunchSizeEXT.x;
	uint at = QI[waveList(waveIndex()) + slot], to = perLayer() + slot;
	PathRec r = PR[at];
	ivec2 px;
	int smp;
	bool second;
	recordOwner(at, px, smp, second);
	gPx = uvec2(px);
	pathSeed(px, smp, second);
	gDim = r.Info & 0x3FFu;
	vec3 o = r.O, d = unpackDir(r.D);
	vec2 c = unpackHalf2x16(r.Cones);
	gTMax = r.Hit;
	trace(o, d, recBits(r.Path, r.Info), c.x, c.y * 0.001, false, false);
	bool plain = payload.t >= 0.0;
	if (plain) {
		float sss = unpackHalf2x16(payload.d[8]).y, trans = unpackHalf2x16(payload.d[11]).y;
		bool volume = ((payload.d[20] | payload.d[21] | payload.d[22] | payload.d[23]) & 0x7FFF7FFFu) != 0u || (payload.d[24] & 0x7FFFu) != 0u;
		plain = !(sss > 0.0 || volume || (trans > 0.0 && unpackHalf2x16(payload.d[12]).x < 0.5));   // (glass yes, what lets light straight through no)
	}
	if (!plain) {
		// For the loop that knows everything
		VB[to].t = -1.0;
		QI[atomicAdd(QCmd[0].x, 1u)] = at;
		return;
	}
	Visible v;
	v.P = o + d * payload.t;
	v.t = payload.t; v.inst = payload.inst; v.prim = payload.prim; v.bary = payload.bary;
	for (int i = 0; i < 7; i++) v.d[i] = payload.d[i];
	for (int i = 0; i < 4; i++) v.d[7 + i] = payload.d[13 + i];
	for (int i = 0; i < 3; i++) v.d[11 + i] = payload.d[17 + i];
	v.d[14] = packHalf2x16(vec2(unpackHalf2x16(payload.d[12]).y, unpackHalf2x16(payload.d[10]).y));
	v.behind = payload.d[11];   // (index of refraction and transmission, of glass)
	VB[to] = v;
}
)GLSL";

	// ...and the light there, and where the path goes next (the same as the loop of the general path does at a plain surface)
	inline const char* kShadeHit = R"GLSL(
layout(local_size_x = 32) in;
void main() {
	uint slot = gl_GlobalInvocationID.x, listArgs = (waveIndex() & 1) == 0 ? 9u : 11u;
	if (slot >= min(QCmd[listArgs].x, waveCap())) return;
	uint at = QI[waveList(waveIndex()) + slot];
	Visible v = VB[perLayer() + slot];
	if (v.t < 0.0) return;
	uint resSlot = atomicAdd(QCmd[13].w, 1u), res = waveResult(resSlot);
	if (resSlot >= 2u * waveCap()) { VB[perLayer() + slot].t = -1.0; QI[atomicAdd(QCmd[0].x, 1u)] = at; return; }
	PathRec r = PR[at];
	ivec2 px;
	int smp;
	bool second;
	recordOwner(at, px, smp, second);
	pathSeed(px, smp, second);
	uint flags = r.Path & 255u, bits = recBits(r.Path, r.Info), depth = (bits >> 8) & 255u;
	if (second) flags |= 256u;
	gDim = r.Info & 0x3FFu;
	vec3 o = r.O, d = unpackDir(r.D), Lo = vec3(0.0);
	vec4 tp = vec4(unpackHalf2x16(r.TP.x), unpackHalf2x16(r.TP.y));
	vec3 T = tp.rgb;
	float lastPdf = tp.w, share = recShare(r.Info), hitT = 0.0, emitted = 0.0;
	if ((flags & (64u | 256u)) == 0u) { flags |= 64u; hitT = min(v.t, 1000.0); }
	HitPayload hit = visiblePayload(v);
	hit.d[11] = v.behind;
	if (unpackHalf2x16(v.behind).y > 0.0) hit.d[12] = packHalf2x16(vec2(1.0, unpackHalf2x16(v.d[14]).x));
	Surf s = unpackSurface(hit, o, d);
	s.P = v.P;
	vec2 cn = unpackHalf2x16(r.Cones);
	cn.x += cn.y * 0.001 * v.t;
	bool scattered = (flags & SCATTERED) != 0u, going = false;
	uint job = 0u;
	PathRec next = r;
	do {
		if (max3(s.emission) > 0.0) {
			bool counts = (flags & SUPPRESS) == 0u && !(scattered && (F.Quality.z & FLAG_NO_EMISSIVE_LIGHT) != 0);
			if (counts) {
				float w = 1.0;
				if (lastPdf > 0.0) {
					float lp = emissivePdf(s.inst, s.prim, o, s.P) * categoryOf(depth);
					if (lp > 0.0) w = powerHeuristic(lastPdf, lp);
				}
				w *= scattered || lastPdf > 0.0 ? F.Params.w : 1.0;
				if ((flags & FOCUSED) != 0u) w *= causticLimit(s.emission * F.Params.w);
				vec3 k = safe(T * s.emission * (I[s.inst].Light >= 0 ? w * share : w));
				if (scattered) k = clampLuma(k, F.Params.x); else emitted += max3(k);
				Lo += k;
			}
		}
		bool mayEnd = (F.Quality.z & FLAG_CACHE) != 0 && (flags & (SCATTERED | SUPPRESS)) == SCATTERED;
		if (mayEnd && cacheable(s)) {
			int level;
			vec3 L;
			if (v.t > cacheVoxel(o, level) && cacheGet(cacheJitter(s.P, s.Ng), s.Ng, L)) {
				atomicAdd(QCmd[6].w, 1u);
				vec3 k = safe(T * L);
				Lo += depth > 1u ? clampLuma(k, F.Params.x) : k;
				break;
			}
		}
		lobeProbabilities(s);
		vec4 u = rnd4();
		if (int(depth) >= F.Quality.x) break;
		bool caster = causticsOn() && isCaster(s.inst);
		if (causticsOn()) causticSeen(s);
		gFocusing = caster && scattered && focuses(s);
		gApart = gReuse = false;
		float category;
		Jobs J;
		J.n = 0;
		directLight(s, (flags & (256u | SCATTERED)) == 256u, J, category);
		pickJob(J);
		vec3 cD, cS;
		gatherCaustics(s, cD, cS);
		vec3 ck = safe(T * (cD + cS));
		Lo += scattered ? clampLuma(ck, F.Params.x) : ck;
		Sample sm = sampleBsdf(s, u);
		vec3 direct = vec3(0.0);
		bool leave = false;
		for (int i = 0; i < J.n; i++) {
			ShadowJob j = J.j[i];
			vec3 so = offsetRay(s.P, dot(s.Ng, j.d) >= 0.0 ? s.Ng : -s.Ng);
			bool colored = false;
			if (j.tmax >= 0.0) {
				rayQueryEXT q;
				rayQueryInitializeEXT(q, uScene, gl_RayFlagsTerminateOnFirstHitEXT, MASK_SHADOW, so, 0.0, j.d, j.tmax);
				while (rayQueryProceedEXT(q)) colored = true;
				if (rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionNoneEXT) continue;
			}
			bool textured = j.inst >= 0 && EL[I[j.inst].Light].Uniform < 0.5;
			if (colored || textured) {
				// (one per vertex is kept; when there is no room, or it focuses light, the loop does this vertex again)
				uint kept = resSlot;
				if (gFocusing || job != 0u || !keepJob((colored ? 1u : 0u) | 4u, so, j.d, j.tmax, T * (j.D + j.S), vec3(0.0), j.inst, j.prim, j.bary, kept)) { leave = true; break; }
				job = kept;
				continue;
			}
			vec3 vis = vec3(1.0);
			if (j.inst >= 0) { vis = EL[I[j.inst].Light].Color; if (gFocusing) vis *= causticLimit(vis * F.Params.w); }
			direct += (j.D + j.S) * vis;
		}
		if (leave) {
			// (what was kept stays in its list without an owner: it is never looked at)
			VB[perLayer() + slot].t = -1.0;
			QI[atomicAdd(QCmd[0].x, 1u)] = at;
			return;
		}
		if (max3(direct) > 0.0) Lo += clampLuma(safe(T * direct), F.Params.x);
		if (!sm.ok) break;
		T *= sm.weight;
		if (sm.lobe == LOBE_TRANSMIT) {
			// Refracted light is only found by following it (see the general path)
			if (scattered) {
				if (caster) flags = (flags | FOCUSED) & ~SUPPRESS;
				else if ((F.Quality.z & FLAG_TINTED_SHADOWS) != 0 && (flags & FOCUSED) == 0u) flags |= SUPPRESS;
			}
			lastPdf = -1.0;
			bits = (bits & 0xFFFFFF00u) | RAY_TRANSMISSION | (sm.delta ? RAY_SINGULAR : RAY_GLOSSY);
			if ((bits >> 28) < 15u) bits += 1u << 28;
			if (!sm.delta) cn.y = max(cn.y, s.rough * s.rough * 500.0);
		}
		else if (sm.lobe == LOBE_SPECULAR) {
			lastPdf = sm.delta ? -1.0 : sm.pdf;
			bits = (bits & 0xFFFFFF00u) | RAY_REFLECTION | (sm.delta ? RAY_SINGULAR : RAY_GLOSSY);
			if (((bits >> 20) & 15u) < 15u) bits += 1u << 20;
			if (caster && scattered && focuses(s)) flags = (flags | FOCUSED) & ~SUPPRESS;
			else flags &= ~FOCUSED;
			if (!sm.delta) { flags &= ~SUPPRESS; if (s.rough > 0.25) flags |= SCATTERED; cn.y = max(cn.y, s.rough * s.rough * 500.0); }
		}
		else {
			lastPdf = sm.pdf;
			bits = (bits & 0xFFFFFF00u) | RAY_DIFFUSE | (sm.lobe == LOBE_TRANSLUCENT ? RAY_TRANSMISSION : RAY_REFLECTION);
			if (((bits >> 16) & 15u) < 15u) bits += 1u << 16;
			flags = (flags | SCATTERED) & ~(SUPPRESS | FOCUSED);
			cn.y = max(cn.y, 250.0);
		}
		depth++;
		float q = clamp(max3(T), 0.05, 1.0);
		if (q < 1.0) { if (rnd4().x > q) break; T /= q; }
		if (max3(T) < 1e-5) break;
		if (depth > 16u) { VB[perLayer() + slot].t = -1.0; QI[atomicAdd(QCmd[0].x, 1u)] = at; return; }
		going = true;
		next = makeRec(offsetRay(s.P, sm.lobe == LOBE_TRANSLUCENT || sm.lobe == LOBE_TRANSMIT ? -s.Ng : s.Ng), sm.L, flags, bits, T, lastPdf, 1.0, cn, gDim);
		next.Info |= (depth - 1u) << 10;
	} while (false);
	// Light that needs materials has an owner now
	if (job != 0u) QI[waveJobs() + atomicAdd(QCmd[13].x, 1u)] = job;
	QI[res] = floatBitsToUint(Lo.x); QI[res + 1u] = floatBitsToUint(Lo.y); QI[res + 2u] = floatBitsToUint(Lo.z);
	QI[res + 3u] = floatBitsToUint(hitT); QI[res + 4u] = floatBitsToUint(emitted);
	QI[res + 6u] = (r.Path & CH_DIFFUSE) != 0u ? 1u : 0u;
	uint pix = uint(px.y) * uint(F.Size.x) + uint(px.x);
	QI[res + 5u] = atomicExchange(QI[waveHeads() + pix], resSlot);
	if (going) PR[at] = next;
	else { PR[at].O = vec3(0.0); PR[at].Hit = 0.0; PR[at].TP.x = 0u; PR[at].Info = REC_DONE; }
}
)GLSL";

	// Light of a wave that needs materials
	inline const char* kRaygenWaveJobs = R"GLSL(
void main() {
	uint a = jobList() + (QI[waveJobs() + gl_LaunchIDEXT.x] - 1u) * 13u, res = waveResult(QI[a]), kind = QI[a + 1u];
	gPixelSeed = hashU(gl_LaunchIDEXT.x + uint(F.Accum.x) * 65537u);
	gIndex = uint(F.Accum.x + Batch.x);
	vec3 from = vec3(uintBitsToFloat(QI[a + 2u]), uintBitsToFloat(QI[a + 3u]), uintBitsToFloat(QI[a + 4u])), vis = vec3(1.0);
	if ((kind & 1u) != 0u) {
		shadow.T = vec3(1.0);
		shadow.hit = 1;
		shadow.seed = hashCombine(gPixelSeed, gIndex * 64u);
		traceRayEXT(uScene, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsSkipClosestHitShaderEXT, MASK_SHADOW, 1, 2, 1, from, 0.0, unpackDir(QI[a + 5u]), uintBitsToFloat(QI[a + 6u]), 1);
		if (shadow.hit != 0) return;
		vis = shadow.T;
	}
	int inst = int(QI[a + 10u]);
	if (inst >= 0) {
		EmissiveLight el = EL[I[inst].Light];
		if (el.Uniform > 0.5) vis *= el.Color;
		else {
			query.inst = inst; query.prim = int(QI[a + 11u]); query.bary = unpackUnorm2x16(QI[a + 12u]); query.cone = 0.01; query.from = from; query.value = vec3(0.0);
			executeCallableEXT(I[inst].Group, 2);
			vis *= query.value;
		}
	}
	vec3 k = clampLuma(safe(vec3(unpackHalf2x16(QI[a + 7u]), unpackHalf2x16(QI[a + 8u]).x) * vis), F.Params.x);
	for (int i = 0; i < 3; i++) QI[res + uint(i)] = floatBitsToUint(uintBitsToFloat(QI[res + uint(i)]) + k[i]);
}
)GLSL";

	// What every pixel does at the end (see the end of kRaygenMain)
	inline const char* kFinish = R"GLSL(
layout(local_size_x = 8, local_size_y = 8) in;
void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	vec4 sumD = vec4(0.0), sumS = vec4(0.0);
	float emitted = 0.0;
	int more = moreSamples(px), records = noLayers() ? 0 : Batch.y + more;
	for (int k = 0; k < records; k++) {
		uint at = recordOf(px, k);
		if ((PR[at].Info & REC_DONE) == 0u) continue;
		vec4 c = vec4(PR[at].O, PR[at].Hit);
		if ((PR[at].Path & CH_DIFFUSE) != 0u) sumD += c; else sumS += c;
		emitted += uintBitsToFloat(PR[at].TP.x);
	}
	// Second paths of glass (what their first ray hit does not count)
	uint pix = recordOf(px, 0);
	if (QCmd[8].x > 0u && VB[pix].t < -1.5) {
		// General path, a thread per sample
		vec4 one[4] = vec4[](vec4(0.0), vec4(0.0), vec4(0.0), vec4(0.0));
		uint from = oneResults() + uint(VB[pix].prim) * uint(Batch.y) * 32u;
		for (int k = 0; k < Batch.y * 2; k++)
			for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) one[i][j] += uintBitsToFloat(QI[from + uint(k * 16 + i * 4 + j)]);
		sumD += one[0]; sumS += one[1];
		addImage(IMG_EMIT, px, one[2]);
		addImage(IMG_SUN, px, one[3]);
	}
	if (F.Adapt2.z > 0.5 && (noLayers() || VB[pix].t < -1.5 || VB[pix].behind != 0u))
		for (uint slot = QI[moreHeads() + pix], n = 0u; slot < uint(F.Adapt2.x) && n < 40u; slot = QI[moreNext() + slot], n++) {
			uint at = moreRecords() + slot;
			if ((PR[at].Info & REC_DONE) == 0u) continue;
			vec4 c = vec4(PR[at].O, (QI[morePixels() + slot] >> 31) != 0u ? 0.0 : PR[at].Hit);
			if ((PR[at].Path & CH_DIFFUSE) != 0u) sumD += c; else sumS += c;
			emitted += uintBitsToFloat(PR[at].TP.x);
		}
	if (F.Adapt2.z > 0.5 && VB[pix].t < -1.5) QI[moreHeads() + pix] = 0xFFFFFFFFu;
	// What the waves found
	if (F.Adapt3.w > 0.0) {
		uint cap = waveCap() * 2u;
		for (uint i = QI[waveHeads() + pix], n = 0u; i < cap && n < 96u; n++) {
			uint res = waveHeads() + perLayer() + i * 8u;
			vec4 c = vec4(uintBitsToFloat(QI[res]), uintBitsToFloat(QI[res + 1u]), uintBitsToFloat(QI[res + 2u]), uintBitsToFloat(QI[res + 3u]));
			if (QI[res + 6u] != 0u) sumD += c; else sumS += c;
			emitted += uintBitsToFloat(QI[res + 4u]);
			i = QI[res + 5u];
		}
		if (VB[pix].t < -1.5) QI[waveHeads() + pix] = 0xFFFFFFFFu;
	}
	addImage(IMG_DIFF, px, sumD);
	addImage(IMG_SPEC, px, sumS);
	if (emitted > 0.0) addImage(IMG_EMIT, px, vec4(0.0, 0.0, 0.0, emitted));
	if (Batch.z != 0) { memoryBarrierImage(); finishPixel(px, max(F.Quality.y, 1) + more); }
}
)GLSL";

	// The state of a path is kept as small as possible: whatever is alive when a ray is traced goes to
	// memory and back (the traversal itself costs almost nothing). Light of the first surface goes
	// straight to the images
	inline const char* kRaygenMain = R"GLSL(
// Clean glass and mirrors: in real time the visible surface is the one behind them (what the filter works on).
// The way there is always the same one; a second path brings what the others give
const uint EXTRA = 256u;

void body() {
#ifdef SPLIT_NEXT
	uint at = QI[gl_LaunchIDEXT.x];
	ivec2 px;
	int base, spp = 1;
	bool second;
	recordOwner(at, px, base, second);
	float emitted = 0.0, firstHit = 0.0;
#else
	ivec2 px = ivec2(gl_LaunchIDEXT.xy);
#ifdef SPLIT
	bool listed = (Batch.w & 65536) != 0;
#ifdef SPLIT_ONE
	{
		uint at = QI[complexList() + gl_LaunchIDEXT.x];
		px = ivec2(at % uint(F.Size.x), at / uint(F.Size.x));
		if (gl_LaunchIDEXT.z == 0u && !noLayers()) PR[recordOf(px, int(gl_LaunchIDEXT.y))].Info = 0u;
	}
	int base = Batch.x + int(gl_LaunchIDEXT.y), spp = 1, layer = int(gl_LaunchIDEXT.y), path0 = int(gl_LaunchIDEXT.z);
#else
	if (listed) {
		uint at = QI[((Batch.w & 131072) != 0 ? overflowList() : complexList()) + gl_LaunchIDEXT.x];
		px = ivec2(at % uint(F.Size.x), at / uint(F.Size.x));
		if (!noLayers()) for (int k = 0; k < Batch.y; k++) PR[recordOf(px, k)].Info = 0u;
		if (F.Adapt2.z > 0.5) QI[moreHeads() + at] = 0xFFFFFFFFu;
		// (what will be seen is not known yet: where it was in the last frame will do. For paths that cost c times more the best number is sqrt(c) times smaller)
		if (F.Adapt.y > 0.0 && (Batch.w & 131072) == 0) chooseMore(px, imageLoad(uImg[IMG_MOTION], px), vec2(0.35));
	}
	int base = Batch.x, spp = Batch.y + (listed ? moreSamples(px) : 0);
#endif
#else
	int base = 0, spp = max(F.Quality.y, 1);
#endif
#endif
	int guideImg = (F.Counts.w & 1) == 0 ? IMG_GUIDE0 : IMG_GUIDE1;
#ifndef SPLIT_NEXT
#ifdef SPLIT
	if (!listed) for (int k = 0; k < spp; k++) PR[recordOf(px, k)].Info = 0u;
	if (base == 0
#ifdef SPLIT_ONE
		&& path0 == 0
#endif
	) {
#else
	{
#endif
	imageStore(uImg[IMG_DALB], px, vec4(0.02, 0.02, 0.02, 0.0));
	imageStore(uImg[IMG_SALB], px, vec4(0.02, 0.02, 0.02, 1.0));
	imageStore(uImg[guideImg], px, vec4(0.0, 0.0, 1e6, 0.0));
	imageStore(uImg[IMG_MOTION], px, vec4(0.0));
	imageStore(uImg[IMG_DIFF], px, vec4(0.0));
	imageStore(uImg[IMG_SPEC], px, vec4(0.0));
	imageStore(uImg[IMG_EMIT], px, vec4(0.0));
	imageStore(uImg[IMG_SUN], px, vec4(0.0));
	}
#endif
	gPx = uvec2(px);

#ifndef SPLIT_NEXT
	const bool second = false;
#endif
#ifdef SPLIT_ONE
	int paths = path0 + 1;
	for (int path = path0; path < path0 + 1; path++) {
#else
	int paths = spp;
	for (int path = 0; path < paths; path++) {
#endif
		int smp = base + path % spp;
		pathSeed(px, smp, second || path >= spp);
		gDim = 0u;
		vec3 o = vec3(0.0), d = vec3(0.0, 0.0, 1.0);
#ifndef SPLIT_NEXT
		{
			vec4 u0 = rnd4();
			// Same sub-pixel offset for the whole image in real time (TAA), free when accumulating
			cameraRay(vec2(px) + 0.5 + (F.Accum.z != 0 ? u0.xy - 0.5 : F.Jitter.xy), u0, o, d);
		}
#endif
		vec3 firstO = o, firstD = d;
		float share = 1.0;                // of the light found next: what the reservoirs do not bring
		float throughDist = 0.0, throughRest = 0.0, throughBend = 0.0, throughId = 0.0;   // what was looked through so far: distance to it, from there on, curvature
		// Path state: o, d, T, Lo, lastPdf, straight, bits, flags, cone, medium
		vec3 T = vec3(1.0), Lo = vec3(0.0);
		float lastPdf = -1.0;     // < 0: emission counts whole (camera, mirrors, refraction)
		float straight = 0.0;     // distance behind the origin where the last real vertex is (straight-through surfaces)
		uint bits = RAY_CAMERA;   // kind of ray | depth << 8 | diffuse << 16 | glossy << 20 | straight << 24 | transmission << 28
		uint flags = path >= spp ? PRIMARY | EXTRA : PRIMARY;
		uint cones = packHalf2x16(vec2(F.PixelCone.x, F.PixelCone.y * 1000.0));
		uint medium[5];

#ifdef SPLIT_NEXT
		{
			PathRec r = PR[at];
			vec4 tp = vec4(unpackHalf2x16(r.TP.x), unpackHalf2x16(r.TP.y));
			o = r.O; d = unpackDir(r.D); T = tp.rgb; lastPdf = tp.w; share = recShare(r.Info); cones = r.Cones; bits = recBits(r.Path, r.Info);
			flags = r.Path & 255u;
			if (second) flags |= EXTRA;
			gDim = r.Info & 0x3FFu;
			gTMax = r.Hit;
		}
		for (int seg = 1; seg < F.Quality.x + 24; seg++) {
#else
		for (int seg = 0; seg < F.Quality.x + 24; seg++) {
#endif
			uint depth = (bits >> 8) & 255u;
			bool primary = (flags & PRIMARY) != 0u;
			bool mayEnd = (F.Quality.z & FLAG_CACHE) != 0 && depth >= 1u && (flags & (SCATTERED | IN_VOLUME | SUPPRESS)) == SCATTERED;
			{
				vec2 c = unpackHalf2x16(cones);
				trace(o, d, bits, c.x, c.y * 0.001, seg == 0, mayEnd);
			}
			pathSeed(px, smp, second || path >= spp);
			float tHit = gCached ? gCachedT : payload.t < 0.0 ? 1e6 : payload.t;
			if (depth == 1u && (flags & (64u | EXTRA)) == 0u) {
				flags |= 64u;
#ifdef SPLIT_NEXT
				firstHit = min(tHit, 1000.0);
#else
				if ((flags & CH_DIFFUSE) != 0u) addImage(IMG_DIFF, px, vec4(0.0, 0.0, 0.0, min(tHit, 1000.0)));
				else addImage(IMG_SPEC, px, vec4(0.0, 0.0, 0.0, min(tHit, 1000.0)));
#endif
			}
			if (gCached) {
#ifdef SPLIT_NEXT
				atomicAdd(QCmd[6].w, 1u);
#endif
				vec3 k = safe(T * gCachedL);
				Lo += depth > 1u ? clampLuma(k, F.Params.x) : k;
				break;
			}

			// ---- Volume between surfaces ----
			bool counted = primary && (flags & EXTRA) != 0u;   // already in the other path
			if ((flags & IN_VOLUME) != 0u) {
				vec2 m0 = unpackHalf2x16(medium[0]), m1 = unpackHalf2x16(medium[1]), m2 = unpackHalf2x16(medium[2]), m3 = unpackHalf2x16(medium[3]), m4 = unpackHalf2x16(medium[4]);
				vec3 volA = vec3(m0, m1.x), volS = vec3(m1.y, m2), volE = vec3(m3, m4.x);
				float volG = m4.y;
				vec3 sigmaT = volA + volS;
				if (max3(volS) > 0.0) {
					vec4 uv = rnd4();
					int ch = min(int(uv.x * 3.0), 2);
					float dist = sigmaT[ch] > 1e-6 ? -log(max(1.0 - uv.y, 1e-7)) / sigmaT[ch] : 1e9;
					vec3 tr = exp(-sigmaT * min(dist, tHit));
					if (max3(volE) > 0.0) {
						vec3 gl = T * volE * (1.0 - tr) / max(sigmaT, vec3(1e-4));
						if (counted) gl = vec3(0.0);
						if (primary) addImage(IMG_EMIT, px, vec4(gl, 0.0)); else Lo += gl;
					}
					if (dist < tHit) {
						if (counted) break;
						T *= volS * tr / max((sigmaT.r * tr.r + sigmaT.g * tr.g + sigmaT.b * tr.b) / 3.0, 1e-8);
						vec3 p = o + d * dist;
						if (primary) {
							vec4 pc = F.PrevViewProj * vec4(p, 1.0), cc = F.ViewProj * vec4(p, 1.0);
							if (smp == 0) {
								imageStore(uImg[guideImg], px, makeGuide(-d, 1.0, distance(p, F.CamPos.xyz), 0.5));
								imageStore(uImg[IMG_DALB], px, vec4(1.0, 1.0, 1.0, 0.0));
								imageStore(uImg[IMG_SALB], px, vec4(1.0));
								imageStore(uImg[IMG_MOTION], px, vec4(pc.xy / pc.w * 0.5 - cc.xy / cc.w * 0.5, distance(p, F.PrevCamPos.xyz), identityHash(0.5)));
							}
							flags = (flags & ~PRIMARY) | CH_DIFFUSE;
						}
						// In-scattering: one punctual light, the sky by chance (HG phase)
						if (F.Counts.x > 0) {
							vec4 ul = rnd4();
							int li = min(int(ul.x * float(F.Counts.x)), F.Counts.x - 1);
							vec3 ld; float ldist;
							vec3 Li = punctualLight(L[li], p, ld, ldist);
							if (max3(Li) > 0.0) {
								softenLight(L[li], p, ul.yz, ld, ldist);
								float c = dot(d, ld), g = volG;
								float phase = (1.0 - g * g) / (4.0 * PI * pow(max(1.0 + g * g - 2.0 * g * c, 1e-4), 1.5));
								Lo += clampLuma(safe(T * Li * visibility(p, ld, ld, ldist) * (phase * float(F.Counts.x))), F.Params.x);
							}
						}
						float g = volG, c;
						if (abs(g) < 1e-3) c = 1.0 - 2.0 * uv.z;
						else { float q = (1.0 - g * g) / (1.0 - g + 2.0 * g * uv.z); c = (1.0 + g * g - q * q) / (2.0 * g); }
						vec3 tt, bb;
						basis(d, tt, bb);
						float st = sqrt(max(1.0 - c * c, 0.0)), a = 2.0 * PI * uv.w;
						d = normalize(tt * (st * cos(a)) + bb * (st * sin(a)) + d * c);
						o = p;
						lastPdf = -1.0;
						straight = 0.0;
						flags = (flags | SCATTERED) & ~(SUPPRESS | FOCUSED);
						bits = (bits & 0xFFFFFF00u) | RAY_DIFFUSE | RAY_REFLECTION;
						bits += 1u << 8;
						if (int(depth) + 1 > F.Quality.x) break;
						float q = clamp(max3(T), 0.05, 0.95);
						if (depth > 2u) { if (rnd4().x > q) break; T /= q; }
						continue;
					}
					T *= tr / max((tr.r + tr.g + tr.b) / 3.0, 1e-8);
				}
				else {
					vec3 tr = exp(-volA * tHit);
					if (max3(volE) > 0.0) {
						vec3 gl = T * volE * mix((1.0 - tr) / max(volA, vec3(1e-4)), vec3(min(tHit, 100.0)), lessThan(volA, vec3(1e-4)));
						if (counted) gl = vec3(0.0);
						if (primary) addImage(IMG_EMIT, px, vec4(gl, 0.0)); else Lo += gl;
					}
					T *= tr;
				}
			}

			// ---- Sky ----
			if (payload.t < 0.0) {
				if (counted) break;
				if (primary) {
					vec3 c = F.Background.a > 0.5 ? envSky(d, 0.0) : F.Background.rgb;
					addImage(IMG_EMIT, px, vec4(T * c, F.Background.a > 0.5 ? max3(T * c) * smoothstep(6.0, 16.0, max3(c)) : 0.0));
					if (smp == 0 && depth == 0u && throughDist <= 0.0) {
						vec4 pc = F.PrevViewProj * vec4(d, 0.0), cc = F.ViewProj * vec4(d, 0.0);
						if (F.CamPos.w < 0.5 && pc.w > 0.0 && cc.w > 0.0) imageStore(uImg[IMG_MOTION], px, vec4(pc.xy / pc.w * 0.5 - cc.xy / cc.w * 0.5, 1e6, 0.0));
					}
				}
				else if ((flags & SUPPRESS) == 0u) {
					vec3 c = envSky(d, 0.0) * F.EnvDist.w;
					float w = 1.0;
					if ((flags & FOCUSED) != 0u && F.EnvDist.z > 0.0) w = causticLimit(c);
					if (lastPdf > 0.0 && F.EnvDist.z > 0.0) w *= powerHeuristic(lastPdf, envPdf(d) * categoryOf(depth));
					vec3 k = safe(T * c * (F.EnvDist.z > 0.0 ? w * share : w));
					Lo += depth > 0u ? clampLuma(k, F.Params.x) : k;
				}
				break;
			}

)GLSL"
	R"GLSL(			Surf s = unpackSurface(payload, o, d);
			bool through = primary && depth == 0u && (bits >> 28) < 8u && ((bits >> 20) & 15u) < 8u && lookThrough(s);
			if (counted && !through) break;
			{ vec2 c = unpackHalf2x16(cones); c.x += c.y * 0.001 * payload.t; cones = packHalf2x16(c); }

			// ---- Emission ----
			if (max3(s.emission) > 0.0 && !counted) {
				float w = 1.0;
				bool counts = true;
				bool scattered = (flags & SCATTERED) != 0u;
				if (!primary) {
					if ((flags & SUPPRESS) != 0u) counts = false;
					else if (scattered && (F.Quality.z & FLAG_NO_EMISSIVE_LIGHT) != 0) counts = false;
					else if (lastPdf > 0.0) {
						float lp = emissivePdf(s.inst, s.prim, o - d * straight, s.P) * categoryOf(depth);
						if (lp > 0.0) w = powerHeuristic(lastPdf, lp);
					}
					w *= scattered || lastPdf > 0.0 ? F.Params.w : 1.0;
					if ((flags & FOCUSED) != 0u) w *= causticLimit(s.emission * F.Params.w);
				}
				if (counts) {
					vec3 k = safe(T * s.emission * (I[s.inst].Light >= 0 ? w * share : w));
					if (primary) addImage(IMG_EMIT, px, vec4(k, max3(k)));
					else {
						if (scattered) k = clampLuma(k, F.Params.x);
#ifdef SPLIT_NEXT
						else emitted += max3(k);
#else
						else addImage(IMG_EMIT, px, vec4(0.0, 0.0, 0.0, max3(k)));
#endif
						Lo += k;
					}
				}
			}

			if (mayEnd && cacheable(s)) {
				int level;
				vec3 L;
				uint tk = TNOW();
				bool known = payload.t > cacheVoxel(o, level) && cacheGet(cacheJitter(s.P, s.Ng), s.Ng, L);
				TADD(9, tk);
				if (known) {
#ifdef SPLIT_NEXT
					atomicAdd(QCmd[6].w, 1u);
#endif
					COUNT(cSaved);
					vec3 k = safe(T * L);
					Lo += depth > 1u ? clampLuma(k, F.Params.x) : k;
					break;
				}
			}
			lobeProbabilities(s);
			vec4 u = rnd4();

			// Fully transparent so far: the next surface is still the visible one
			bool invisible = primary && s.trans > 0.99 && !s.refr && (s.mirror || s.rough <= 0.05) && s.specScale <= 0.0 && max3(s.F0) <= 0.0;

			// Curved glass and mirrors bring what they show close to them
			bool reuse = primary && depth == 0u && !through && throughDist <= 0.0 && !counted && s.translucent < 0.01 && max3(s.diffuse) > 0.003 && (F.Quality.z & FLAG_REUSE) != 0;
			float rest = throughRest + payload.t, seemDist = throughDist + rest / (1.0 + 2.0 * throughBend * rest);
			if (primary && !invisible && smp == 0 && !counted) {
				float nv = clamp(dot(s.N, s.V), 0.0, 1.0);
				vec3 dAlb = s.diffuse * mix(vec3(1.0), s.sssAlbedo / max(s.diffuse, vec3(1e-3)), s.sssWeight * step(1e-3, max3(s.diffuse)));
				vec3 sAlb = envBRDF(s.F0, s.f90, s.rough, nv) + vec3(s.coat * 0.05) + s.sheen * s.sheenTint * 0.1;
				if (s.trans > 0.0) sAlb = mix(sAlb, vec3(1.0), s.trans);
				if (F.Quality.w > 0 && F.Quality.w < 7) dAlb = sAlb = vec3(1.0);
				// Tint of what is in front (colored transparent surfaces, absorption) is part of the albedo: the light behind filters clean
				vec3 tint = max(T, vec3(0.02));
				// (alpha: diffuse light per unit of this albedo that reservoirs bring, 0 = none here)
				float kd = 0.0;
				if (reuse) {
					vec3 f = (1.0 - schlick(s.F0, s.f90, sqrt(clamp(0.5 + 0.5 * nv, 0.0, 1.0)))) * s.diffuse * ((1.0 - s.translucent) * (1.0 - s.sssWeight));
					if (s.coat > 0.0) f *= s.coatTint * (1.0 - s.coat * (s.coatF0 + (1.0 - s.coatF0) * pow5(1.0 - nv)));
					kd = luma(T * f) / luma(max(dAlb * tint, vec3(0.02)));
				}
				imageStore(uImg[IMG_DALB], px, vec4(max(dAlb * tint, vec3(0.02)), kd));
				bool behind = throughDist > 0.0;
				// (what the glass itself reflects goes to the specular image: not divided by anything)
				imageStore(uImg[IMG_SALB], px, through || behind ? vec4(1.0, 1.0, 1.0, s.rough) : vec4(max(sAlb * tint, vec3(0.02)), s.mirror ? 0.0 : s.rough));
				imageStore(uImg[guideImg], px, !behind ? makeGuide(s.N, through ? 0.12 : s.mirror ? 0.0 : s.rough, distance(s.P, F.CamPos.xyz), I[s.inst].Identity)
					// Behind glass or in a mirror: as far as the light came, the .25 says so
					: makeGuide(s.N, through ? 0.12 : max(s.rough, 0.12), seemDist, mod(throughId * 31.0 + I[s.inst].Identity, 1000000.0) + 1.25));
				uvec3 idx = I[s.inst].Indices.i[s.prim];
				VertexRef pv = I[s.inst].PrevVertices;
				vec2 b = unpackUnorm2x16(payload.bary);
				vec3 prev = pv.v[idx.x].P * (1.0 - b.x - b.y) + pv.v[idx.y].P * b.x + pv.v[idx.z].P * b.y;
				prev = (I[s.inst].PrevModel * vec4(prev, 1.0)).xyz;
				vec3 now = s.P;
				if (throughDist > 0.0) {
					// Where it appears to be. (Through glass it moves as it does; the movement in a mirror is not followed)
					now = firstO + firstD * seemDist;
					prev = (bits & RAY_TRANSMISSION) != 0u ? now + prev - s.P : now;
				}
				vec4 pc = F.PrevViewProj * vec4(prev, 1.0), cc = F.ViewProj * vec4(now, 1.0);
				imageStore(uImg[IMG_MOTION], px, vec4(pc.xy / pc.w * 0.5 - cc.xy / cc.w * 0.5, distance(prev, F.PrevCamPos.xyz), identityHash(!behind ? I[s.inst].Identity : mod(throughId * 31.0 + I[s.inst].Identity, 1000000.0) + 1.25)));
				if (F.Quality.w > 0 && F.Quality.w < 7) {
					vec3 debug = vec3(0.0);
					switch (F.Quality.w) {
						case 1: debug = s.base; break;
						case 2: debug = s.N * 0.5 + 0.5; break;
						case 3: debug = vec3(s.rough, s.metallic, s.trans); break;
						case 4: debug = s.emission; break;
						case 5: debug = vec3(b, 0.0); break;
						case 6: debug = vec3(hashU(uint(s.inst) * 3u + 1u) & 255u, hashU(uint(s.inst) * 7u + 2u) & 255u, hashU(uint(s.inst) * 11u + 3u) & 255u) / 255.0; break;
					}
					imageStore(uImg[IMG_EMIT], px, vec4(debug, 0.0));
					break;
				}
			}
			if (int(depth) >= F.Quality.x) break;

			// ---- Direct light ----
			vec3 nD, nS;
			float category = 1.0;
			Jobs J;
			J.n = 0;
			bool caster = causticsOn() && isCaster(s.inst);
			if (causticsOn()) causticSeen(s);
			gFocusing = caster && (flags & SCATTERED) != 0u && focuses(s);
			gApart = primary && !through && throughDist <= 0.0 && (F.Quality.z & FLAG_DIRECT) != 0;
			gUnshadowed = vec3(0.0);
			gReuse = reuse && !invisible;
			if (!invisible && !counted) {
				uint td = TNOW();
				directLight(s, depth == 0u || (flags & (EXTRA | SCATTERED)) == EXTRA, J, category);
				pickJob(J);
				TADD(5, td);
				if (gApart) addImage(IMG_SUN, px, vec4(safe(T * gUnshadowed), 1.0));
				gApart = gReuse = false;
				vec3 cD, cS;
				uint tg = TNOW();
				gatherCaustics(s, cD, cS);
				TADD(10, tg);
				if (primary) {
					if (max3(cD) > 0.0) addImage(IMG_DIFF, px, vec4(safe(T * cD), 0.0));
					if (max3(cS) > 0.0) addImage(IMG_SPEC, px, vec4(safe(T * cS), 0.0));
				}
				else Lo += (flags & SCATTERED) != 0u ? clampLuma(safe(T * (cD + cS)), F.Params.x) : safe(T * (cD + cS));
			}

			// ---- Next direction ----
			float boost = 1.0;
			if (through) {
				float major = luma(specularF(s, clamp(dot(s.N, s.V), 0.0, 1.0)));
				bool reflection = major > 0.5 || s.trans < 0.5;
				bool both = s.trans > 0.5 && major < 0.999;
				if (both && !counted && paths == spp) paths = 2 * spp;
				if (counted) {
					// Here, or at a surface further on (inside there is usually one more, with the reflection of normal incidence)
					float minor = min(major, 1.0 - major), leave = minor / (minor + 0.05);
					if (both && rnd4().x < leave) { reflection = !reflection; flags &= ~PRIMARY; boost = 1.0 / leave; }
					else if (both) boost = 1.0 / (1.0 - leave);
				}
				onlyLobe(s, reflection);
			}
			uint tb = TNOW();
			Sample sm = sampleBsdf(s, u);
			TADD(6, tb);
			vec3 hitP = s.P, hitNg = s.Ng;
			if (J.n > 0) {
				gSeparate = primary && (F.Quality.z & FLAG_DIRECT) != 0;
				traceJobs(J, hitP, hitNg, nD, nS);
				gSeparate = false;
				if (through) addImage(IMG_EMIT, px, vec4(safe(T * (nD + nS)), 0.0));
				else if (primary) { if (max3(gSunLight) > 0.0) addImage(IMG_SUN, px, vec4(safe(T * gSunLight), 0.0)); addImage(IMG_DIFF, px, vec4(safe(T * nD), 0.0)); addImage(IMG_SPEC, px, vec4(safe(T * nS), 0.0)); }
				else Lo += clampLuma(safe(T * (nD + nS)), F.Params.x);
			}
			if (!sm.ok) break;
			T *= boost;
			if (sm.lobe != LOBE_STRAIGHT) share = reuse && !invisible && sm.lobe != LOBE_SUBSURFACE && sm.lobe != LOBE_TRANSMIT ? sm.spec : 1.0;
			if (through && (flags & PRIMARY) != 0u) {
				if (throughDist > 0.0) throughRest += payload.t;
				else {
					throughDist = payload.t;
					uvec3 idx = I[s.inst].Indices.i[s.prim];
					Vertex a = I[s.inst].Vertices.v[idx.x], b = I[s.inst].Vertices.v[idx.y];
					vec3 edge = (I[s.inst].Model * vec4(a.P - b.P, 0.0)).xyz;
					throughBend = length(normalize(a.N) - normalize(b.N)) / max(length(edge), 1e-5);
				}
				throughId = mod(throughId * 31.0 + I[s.inst].Identity, 1000000.0);
			}
			if (primary && !invisible && !through)
				flags = (flags & ~PRIMARY) | (sm.lobe == LOBE_DIFFUSE || sm.lobe == LOBE_TRANSLUCENT || sm.lobe == LOBE_SUBSURFACE ? CH_DIFFUSE : CH_SPECULAR);
			bool across = sm.lobe == LOBE_TRANSMIT || sm.lobe == LOBE_STRAIGHT;
			vec2 cn = unpackHalf2x16(cones);
			if (sm.lobe == LOBE_SUBSURFACE) {
				vec3 P, N;
				uint ts = TNOW();
				vec3 w = subsurface(hitP, s.N, hitNg, s.inst, s.sssAlbedo, s.sssRadius, P, N);
				TADD(7, ts);
				T *= w * sm.weight;
				if (max3(T) <= 0.0) break;
				// Leaves as diffuse light
				Surf e;
				e.inst = s.inst; e.prim = -1; e.metallic = 0.0; e.rough = 1.0; e.ax = e.ay = 1.0; e.ior = 1.5; e.refr = false; e.front = true; e.specScale = 0.0; e.base = vec3(1.0);
				e.P = P; e.N = N; e.Ng = N; e.V = N;
				basis(N, e.T, e.B);
				e.diffuse = vec3(1.0); e.F0 = vec3(0.0); e.f90 = 0.0; e.trans = 0.0; e.mirror = false; e.sssWeight = 0.0; e.translucent = 0.0; e.coat = 0.0; e.sheen = 0.0;
				e.pD = 1.0; e.pS = e.pT = e.pC = e.pH = e.pL = e.pX = 0.0;
				gFocusing = gApart = gReuse = false;
				directLight(e, depth == 0u, J, category);
				pickJob(J);
				vec3 cD, cS;
				gatherCaustics(e, cD, cS);
				traceJobs(J, P, N, nD, nS);
				vec3 k = safe(T * (nD + cD));
				Lo += depth > 0u ? clampLuma(k, F.Params.x) : k;
				vec4 uc = rnd4();
				o = offsetRay(P, N);
				d = cosineSample(N, uc.xy);
				lastPdf = max(dot(N, d), 1e-4) / PI;
				straight = 0.0;
				bits = ((bits & 0xFFFFFF00u) | RAY_DIFFUSE | RAY_REFLECTION) + (1u << 16);
				flags = (flags | SCATTERED) & ~(SUPPRESS | FOCUSED);
				cn.y = max(cn.y, 250.0);
			}
			else {
				T *= sm.weight;
				straight = sm.lobe == LOBE_STRAIGHT ? straight + payload.t : 0.0;
				o = offsetRay(hitP, across || sm.lobe == LOBE_TRANSLUCENT ? -hitNg : hitNg);
				d = sm.L;
				if (across) {
					// Refracted light is only found by following it (shadow rays go straight through glass,
					// so after a diffuse bounce they already counted it)
					if (sm.lobe == LOBE_TRANSMIT && s.refr && (flags & SCATTERED) != 0u) {
						if (caster) flags = (flags | FOCUSED) & ~SUPPRESS;
						else if ((F.Quality.z & FLAG_TINTED_SHADOWS) != 0 && (flags & FOCUSED) == 0u) flags |= SUPPRESS;
					}
					if (sm.lobe == LOBE_STRAIGHT) { if (((bits >> 24) & 15u) < 15u) bits += 1u << 24; }
					else {
						lastPdf = -1.0;
						bits = (bits & 0xFFFFFF00u) | RAY_TRANSMISSION | (sm.delta ? RAY_SINGULAR : RAY_GLOSSY);
						if ((bits >> 28) < 15u) bits += 1u << 28;
						if (!sm.delta) cn.y = max(cn.y, s.rough * s.rough * 500.0);
					}
					// Volume inside the object
					if (max3(s.volA + s.volS + s.volE) > 0.0) {
						if (s.front) {
							flags |= IN_VOLUME;
							medium[0] = packHalf2x16(s.volA.xy); medium[1] = packHalf2x16(vec2(s.volA.z, s.volS.x)); medium[2] = packHalf2x16(s.volS.yz);
							medium[3] = packHalf2x16(s.volE.xy); medium[4] = packHalf2x16(vec2(s.volE.z, s.volG));
						}
						else flags &= ~IN_VOLUME;
					}
					else if (!s.front) flags &= ~IN_VOLUME;
				}
				else if (sm.lobe == LOBE_SPECULAR) {
					lastPdf = sm.delta ? -1.0 : sm.pdf;
					bits = (bits & 0xFFFFFF00u) | RAY_REFLECTION | (sm.delta ? RAY_SINGULAR : RAY_GLOSSY);
					if (((bits >> 20) & 15u) < 15u) bits += 1u << 20;
					if (caster && (flags & SCATTERED) != 0u && focuses(s)) flags = (flags | FOCUSED) & ~SUPPRESS;
					else flags &= ~FOCUSED;
					if (!sm.delta) { flags &= ~SUPPRESS; if (s.rough > 0.25) flags |= SCATTERED; cn.y = max(cn.y, s.rough * s.rough * 500.0); }
				}
				else {
					lastPdf = sm.pdf;
					bits = (bits & 0xFFFFFF00u) | RAY_DIFFUSE | (sm.lobe == LOBE_TRANSLUCENT ? RAY_TRANSMISSION : RAY_REFLECTION);
					if (((bits >> 16) & 15u) < 15u) bits += 1u << 16;
					flags = (flags | SCATTERED) & ~(SUPPRESS | FOCUSED);
					cn.y = max(cn.y, 250.0);
				}
			}
			cones = packHalf2x16(cn);
			if (sm.lobe == LOBE_STRAIGHT || (through && (flags & PRIMARY) != 0u)) { if (seg > F.Quality.x + 18) break; }
			else {
				if (((bits >> 8) & 255u) < 255u) bits += 1u << 8;
				depth++;
				COUNT(cBounce);
			}
			// Russian roulette
			if (depth >= 1u) {
				float q = clamp(max3(T) * (depth == 1u ? 1.5 : 1.0), 0.05, 1.0);
				if (q < 1.0) { if (rnd4().x > q) break; T /= q; }
			}
			if (max3(T) < 1e-5) break;
#if defined(SPLIT) && !defined(SPLIT_NEXT)
			// The rest of the path belongs to the next passes
			if (depth == 1u && path < spp && !noLayers() && (flags & (IN_VOLUME | PRIMARY)) == 0u && straight == 0.0) {
				PR[recordOf(px,
#ifdef SPLIT_ONE
					layer
#else
					path
#endif
				)] = makeRec(o, d, flags, bits, T, lastPdf, share, unpackHalf2x16(cones), gDim);
				break;
			}
			if (depth == 1u && (path >= spp || noLayers()) && F.Adapt2.z > 0.5 && (flags & (IN_VOLUME | PRIMARY)) == 0u && straight == 0.0) {
				uint slot = atomicAdd(QCmd[3].w, 1u);
				if (slot < uint(F.Adapt2.x)) {
					atomicMax(QCmd[3].x, (slot + 32u) / 32u);
					uint pix = uint(px.y) * uint(F.Size.x) + uint(px.x);
					PR[moreRecords() + slot] = makeRec(o, d, flags, bits, T, lastPdf, share, unpackHalf2x16(cones), gDim);
#ifdef SPLIT_ONE
					QI[morePixels() + slot] = pix | (uint(path < spp ? layer : 8 | layer) << 28);
					QI[moreNext() + slot] = atomicExchange(QI[moreHeads() + pix], slot);
#else
					QI[morePixels() + slot] = pix | (uint(path < spp ? path : 8 | (path % spp)) << 28);
					QI[moreNext() + slot] = QI[moreHeads() + pix];
					QI[moreHeads() + pix] = slot;
#endif
					// (what it found until here)
					if ((flags & CH_DIFFUSE) != 0u) addImage(IMG_DIFF, px, vec4(Lo, 0.0)); else addImage(IMG_SPEC, px, vec4(Lo, 0.0));
					Lo = vec3(0.0);
					break;
				}
			}
#endif
		}
#ifdef SPLIT_NEXT
		PR[at].O = Lo; PR[at].TP.x = floatBitsToUint(emitted); PR[at].Hit = firstHit;
		PR[at].Info = REC_DONE;
		return;
#else
		if ((flags & CH_DIFFUSE) != 0u) addImage(IMG_DIFF, px, vec4(Lo, 0.0));
		else if ((flags & (CH_SPECULAR | EXTRA)) != 0u) addImage(IMG_SPEC, px, vec4(Lo, 0.0));
		else addImage(IMG_EMIT, px, vec4(Lo, 0.0));
#endif
	}
#ifdef PT_COUNT
	atomicAdd(Cnt[0], cRadiance); atomicAdd(Cnt[1], cShadow); atomicAdd(Cnt[2], cSss); atomicAdd(Cnt[3], cCall);
	atomicAdd(Cnt[4], uint(spp)); atomicAdd(Cnt[5], cBounce); atomicAdd(Cnt[6], cSaved);
#endif

#ifndef SPLIT
	finishPixel(px, spp);
#endif
}
void main() {
	uint t0 = TNOW();
	body();
#ifdef SPLIT_ONE
	uint to = oneResults() + ((gl_LaunchIDEXT.x * uint(Batch.y) + gl_LaunchIDEXT.y) * 2u + gl_LaunchIDEXT.z) * 16u;
	for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) QI[to + uint(i * 4 + j)] = floatBitsToUint(gOne[i][j]);
#endif
#ifdef PT_CLOCK
	TADD(0, t0);
#ifdef SPLIT_NEXT
	tickFlush(64, gl_LaunchIDEXT.x);
#else
	tickFlush(48, gl_LaunchIDEXT.x);
#endif
#endif
}
)GLSL";

	// ============================================================================
	// CAUSTICS
	// ============================================================================

	// Photons of the frame: lists in a hash grid. The light that reaches a rough surface through glass or
	// off polished metal belongs to them; everything else to the paths, so nothing is counted twice
	inline const char* kCaustics = R"GLSL(
struct Photon { vec3 P; uint RG; uint B; uint Dir; uint Normal; uint Next; };       // Dir: towards where the light came from
struct CausticPair { vec4 Sphere; ivec4 Ids; vec4 Pick; };                          // light (-1 sky, -2 emissive meshes), instance | cdf, probability
layout(set = 0, binding = 14, scalar) buffer PhotonHeadB { uint PH[]; };            // first photon + 1, photons of the cell... then how many in total
layout(set = 0, binding = 15, scalar) buffer PhotonB { Photon PB[]; };
layout(set = 0, binding = 16, std430) readonly buffer CausticPairB { CausticPair CP[]; };
layout(set = 0, binding = 17, scalar) buffer CausticSeenB { uint CS[]; };           // per instance: times seen, times it was able to focus light
const uint PHOTON_CELLS = 1u << 18, PHOTON_VISITS = 32u;
uint photonCell(ivec3 c) {
	uint h = hashU(uint(c.x) + 0x9E3779B9u);
	h = hashU(h ^ (uint(c.y) * 0x85EBCA6Bu));
	return hashU(h ^ (uint(c.z) * 0xC2B2AE35u)) & (PHOTON_CELLS - 1u);
}
// One bit per block of 8 x 8 x 8 cells with photons around: nothing else to look up almost everywhere
uint photonBlock(ivec3 b) { return photonCell(b ^ ivec3(0x2F61, 0x5A13, 0x39C7)); }
bool photonsNear(vec3 P) { uint b = photonBlock(ivec3(floor(P * F.Caustic.y * 0.125))); return (PH[PHOTON_CELLS * 2u + 4u + (b >> 5)] & (1u << (b & 31u))) != 0u; }
bool causticsOn() { return (F.Quality.z & FLAG_CAUSTICS) != 0; }
bool isCaster(int inst) { return I[inst].Pad > 1.5; }
// Able to focus light: what its polished lobes send on is the business of the photons
bool focuses(Surf s) { return (s.trans > 0.5 && s.refr) || (s.metallic > 0.7 && s.rough < 0.2); }
// Light as paths see it behind such a surface: up to a limit. What exceeds it arrives as photons
float causticLimit(vec3 L) { float m = max3(L); return m > F.Caustic.w ? F.Caustic.w / m : 1.0; }
void causticSeen(Surf s) {
	if (((gPixelSeed ^ (gIndex * 0x9E3779B9u)) & 31u) != 0u) return;
	atomicAdd(CS[s.inst * 2], 1u);
	if (focuses(s)) atomicAdd(CS[s.inst * 2 + 1], 1u);
}
void gatherCaustics(Surf s, out vec3 D, out vec3 S) {
	D = vec3(0.0);
	S = vec3(0.0);
	float r = F.Caustic.x;
	if (r <= 0.0 || (max3(s.diffuse) < 0.002 && (s.rough <= 0.25 || s.trans > 0.5)) || !photonsNear(s.P)) return;
	ivec3 first = ivec3(floor((s.P - r) * F.Caustic.y));
	float norm = 2.0 / (PI * r * r * F.Caustic.z);
	for (int k = 0; k < 8; k++) {
		ivec3 c = first + ivec3(k & 1, (k >> 1) & 1, k >> 2);
		uint cell = photonCell(c), at = PH[cell * 2u];
		if (at == 0u) continue;
		vec3 cd = vec3(0.0), cs = vec3(0.0);
		uint seen = 0u;
		while (at != 0u && seen < PHOTON_VISITS) {
			Photon p = PB[at - 1u];
			at = p.Next;
			seen++;
			vec3 v = p.P - s.P;
			float d2 = dot(v, v) / (r * r);
			if (d2 >= 1.0 || abs(dot(v, s.Ng)) > 0.4 * r || any(notEqual(ivec3(floor(p.P * F.Caustic.y)), c)) || dot(unpackDir(p.Normal), s.Ng) < 0.6) continue;
			vec3 Ld = unpackDir(p.Dir);
			Eval e = evalBsdf(s, Ld, false);
			vec3 flux = vec3(unpackHalf2x16(p.RG), unpackHalf2x16(p.B).x) * ((1.0 - d2) / max(dot(s.N, Ld), 0.05));
			cd += flux * e.diff;
			if (s.rough > 0.25) cs += flux * e.spec;
		}
		float scale = norm * float(PH[cell * 2u + 1u]) / float(max(seen, 1u));   // a crowded cell: part of its photons stands for all
		D += cd * scale;
		S += cs * scale;
	}
}
)GLSL";

	// Shadows of sun, point and spot lights at the visible surfaces (a pass of its own: almost nothing is alive
	// across its rays, the paths would pay for every light). The diffuse light is there already, without them
	inline const char* kRaygenDirect = R"GLSL(
void main() {
	ivec2 px = ivec2(gl_LaunchIDEXT.xy);
	vec4 sun = imageLoad(uImg[IMG_SUN], px);
	if (sun.a < 0.5 || max3(sun.rgb) <= 0.0) return;
	vec4 guide = imageLoad(uImg[IMG_GUIDE0 + (F.Counts.w & 1)], px);
	vec3 N = guideNormal(guide), P = F.CamPos.xyz + pixelRay(vec2(px) + 0.5 + F.Jitter.xy) * guide.z;
	float lift = max(guide.z * 3e-4, 2e-4);
	gPixelSeed = hashU(uint(px.x) + uint(px.y) * 65537u + 0x7F4A7C15u);
	gIndex = uint(F.Accum.x);
	gDim = 0u;
	int count = F.Counts.x, m = min(count, 16), n = 0;
	float w[16], sum = 0.0;
	int id[16];
	uint h = hashCombine(gPixelSeed, gIndex * 977u);
	for (int k = 0; k < m; k++) {
		int i = k;
		if (count > 16) { h = hashU(h + uint(k)); i = int(h % uint(count)); }
		vec3 d;
		float dist;
		float v = luma(punctualLight(L[i], P, d, dist)) * (max(dot(N, d), 0.0) + 0.01);
		if (v <= 1e-6) continue;
		w[n] = v; id[n] = i; sum += v; n++;
	}
	const int RAYS = 4;
	bool every = n <= RAYS;
	vec3 num = vec3(0.0), den = vec3(0.0);
	float start = rnd4().x;
	for (int r = 0; r < (every ? n : RAYS); r++) {
		int k = r;
		if (!every) {
			float x = (float(r) + start) / float(RAYS) * sum;
			for (k = 0; k < n - 1; k++) { if (x < w[k]) break; x -= w[k]; }
		}
		Light l = L[id[k]];
		vec3 d;
		float dist;
		vec3 Li = punctualLight(l, P, d, dist) * (max(dot(N, d), 0.0) + 0.01);
		if (!every) Li *= sum / max(w[k], 1e-6);
		vec3 vis = vec3(1.0);
		if (l.Cone.w < 0.5) {
			softenLight(l, P, rnd4().xy, d, dist);
			vec3 side = dot(N, d) >= 0.0 ? N : -N;
			vis = visibility(P + side * lift, side, d, dist);
		}
		num += Li * vis;
		den += Li;
	}
	imageStore(uImg[IMG_SUN], px, vec4(sun.rgb * num / max(den, vec3(1e-6)), 1.0));
}
)GLSL";

	// Diffuse light of emissive meshes and the sky at the visible surfaces: ReSTIR (Bitterli et al. 2020).
	// Few candidates per pixel; the good ones pass from frame to frame and from pixel to pixel
	inline const char* kRaygenReuse = R"GLSL(
struct Res { uint Sel; uint Prim; uint UV; float W; };   // sky (bit 31) | confidence << 24 | instance; point of the triangle or direction
layout(set = 0, binding = 18, scalar) buffer ReservoirB { Res RS[]; };
const uint RES_SKY = 0x80000000u;
const float MAX_M = 20.0;
uint gH;
float rnd() { gH = hashU(gH + 0x9e3779b9u); return float(gH >> 8) / 16777216.0; }
uint resAt(ivec2 p, int half_) { return (uint(half_) * uint(F.Size.y) + uint(p.y)) * uint(F.Size.x) + uint(p.x); }
float resM(Res r) { return float((r.Sel >> 24) & 127u); }
uint resSel(Res r, float M) { return (r.Sel & 0x80FFFFFFu) | (uint(M + 0.5) << 24); }
// Light a sample sends here without shadows (geometry and cosine in), its luminance is the target
vec3 target(Res r, vec3 P, vec3 N, out vec3 d, out float dist) {
	dist = 1e7;
	if ((r.Sel & RES_SKY) != 0u) {
		d = unpackDir(r.UV);
		return envSky(d, 0.0) * max(dot(N, d), 0.0);
	}
	Instance o = I[r.Sel & 0xFFFFFFu];
	d = N;
	if (o.Light < 0) return vec3(0.0);
	EmissiveLight el = EL[o.Light];
	if (r.Prim >= el.Triangles) return vec3(0.0);
	vec3 p0, p1, p2;
	emissiveTriangle(o, int(r.Prim), p0, p1, p2);
	vec2 b = unpackUnorm2x16(r.UV);
	vec3 n = normalize(cross(p1 - p0, p2 - p0)), v = p0 * (1.0 - b.x - b.y) + p1 * b.x + p2 * b.y - P;
	float d2 = max(dot(v, v), 1e-8);
	dist = sqrt(d2);
	d = v / dist;
	return (el.Uniform > 0.5 ? el.Color : vec3(el.Radiance)) * (F.Params.w * max(dot(N, d), 0.0) * abs(dot(n, d)) / d2);
}
struct Pool { Res r; float p; float sum; float M; };
void add(inout Pool o, Res r, float p, float w, float M) {
	o.M += M;
	if (w <= 0.0 || isnan(w) || isinf(w)) return;
	o.sum += w;
	if (rnd() * o.sum < w) { o.r = r; o.p = p; }
}
float weightOf(Pool o) { return o.p > 0.0 && o.M > 0.0 ? o.sum / (o.M * o.p) : 0.0; }
bool similar(ivec2 q, vec4 guide, vec3 N, vec3 was) {
	if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ivec2(F.Size.xy)))) return false;
	vec4 g = imageLoad(uImg[IMG_GUIDE0 + 1 - (F.Counts.w & 1)], q);
	if (g.w != guide.w || dot(guideNormal(g), N) < 0.9) return false;
	vec3 p = F.PrevCamPos.xyz + prevPixelRay(vec2(q) + 0.5) * g.z;
	return abs(dot(p - was, guideNormal(g))) < max(0.01 * g.z, 0.01);
}
// (O is a little above P: the ray to the same point of the light is another one)
vec3 visibleLight(vec3 O, vec3 P, vec3 N, vec3 d, float dist) {
	if (dist > 1e6) return visibility(O, N, d, dist);
	vec3 v = P + d * dist - O;
	float l = length(v);
	return visibility(O, N, v / max(l, 1e-6), max(l * 0.9995 - 1e-4, 0.0));
}
void main() {
	ivec2 px = ivec2(gl_LaunchIDEXT.xy);
	int cur = F.Counts.w & 1;
	uint at = resAt(px, cur);
	float kd = imageLoad(uImg[IMG_DALB], px).a;
	if (kd <= 0.0) { RS[at] = Res(0u, 0u, 0u, 0.0); return; }
	vec4 guide = imageLoad(uImg[IMG_GUIDE0 + cur], px);
	vec3 N = guideNormal(guide), P = F.CamPos.xyz + pixelRay(vec2(px) + 0.5 + F.Jitter.xy) * guide.z;
	vec3 O = P + N * max(guide.z * 3e-4, 2e-4);
	gPixelSeed = hashU(uint(px.x) + uint(px.y) * 65537u + 0x2545F491u);
	gIndex = uint(F.Accum.x);
	gDim = 0u;
	gH = hashCombine(gPixelSeed, uint(F.Accum.x));

	// ---- New candidates ----
	bool hasE = F.Counts.y > 0 && (F.Quality.z & FLAG_NO_EMISSIVE_LIGHT) == 0, hasS = F.EnvDist.z > 0.0;
	Pool now = Pool(Res(0u, 0u, 0u, 0.0), 0.0, 0.0, 0.0);
	const int CANDIDATES = 4;
	float offset = rnd();
	vec3 d, dNow = N;
	float dist, distNow = 0.0;
	if (hasE) for (int i = 0; i < CANDIDATES; i++) {
		float x = fract((float(i) + offset) / float(CANDIDATES)), y = rnd(), z = rnd(), w = rnd();
		int lo = 0, hi = F.Counts.y - 1;
		while (lo < hi) { int mid = (lo + hi) >> 1; if (EL[mid].Cdf < x) lo = mid + 1; else hi = mid; }
		EmissiveLight el = EL[lo];
		Instance o = I[el.Instance];
		int tl = 0, th = int(el.Triangles) - 1;
		while (tl < th) { int mid = (tl + th) >> 1; if (o.Cdf.c[mid] < y) tl = mid + 1; else th = mid; }
		float tri = o.Cdf.c[tl] - (tl > 0 ? o.Cdf.c[tl - 1] : 0.0);
		vec3 p0, p1, p2;
		emissiveTriangle(o, tl, p0, p1, p2);
		float area = 0.5 * length(cross(p1 - p0, p2 - p0)), r = sqrt(z);
		Res c = Res(uint(el.Instance), uint(tl), packUnorm2x16(vec2(r * (1.0 - w), r * w)), 0.0);
		float p = luma(target(c, P, N, d, dist));
		add(now, c, p, p * area / max(el.Prob * tri * float(CANDIDATES), 1e-12), 0.0);
	}
	if (hasS) for (int i = 0; i < CANDIDATES; i++) {
		float x = fract((float(i) + offset) / float(CANDIDATES)), y = rnd(), z = rnd(), w = rnd(), pdf;
		vec3 e = envSample(vec2(x, y), vec2(z, w), pdf);
		Res c = Res(RES_SKY, 0u, packDir(e), 0.0);
		float p = luma(target(c, P, N, d, dist));
		if (pdf > 0.0) add(now, c, p, p / (pdf * float(CANDIDATES)), 0.0);
	}
	now.M = 1.0;
	vec3 visNow = vec3(0.0);
	float W = weightOf(now);
	if (W > 0.0) {
		target(now.r, P, N, dNow, distNow);
		visNow = visibleLight(O, P, N, dNow, distNow);
		if (max3(visNow) <= 0.0) W = 0.0;
	}
	Pool o = Pool(now.r, now.p, W * now.p, 1.0);
	bool fresh = true;

	// ---- The last frame: here, and around ----
	vec4 motion = imageLoad(uImg[IMG_MOTION], px);
	vec2 uv = (vec2(px) + 0.5) * F.Size.zw + motion.xy;
	ivec2 back = ivec2(floor(uv * F.Size.xy));
	vec3 was = F.PrevCamPos.xyz + prevPixelRay(uv * F.Size.xy) * motion.z;
	bool known = F.Caustic2.y > 0.5;
	if (known && similar(back, guide, N, was)) {
		Res r = RS[resAt(back, 1 - cur)];
		float M = min(resM(r), MAX_M), p = r.W > 0.0 ? luma(target(r, P, N, d, dist)) : 0.0;
		uint before = o.r.Sel ^ o.r.UV;
		float s = o.sum;
		add(o, r, p, p * r.W * M, M);
		if (o.sum > s && (o.r.Sel ^ o.r.UV) != before) fresh = false;
	}
	Res keep = o.r;
	float keepW = weightOf(o), keepM = o.M;
	bool kept = true;
	// (only where there is little history: neighbours see other things)
	if (known && o.M < 8.0) for (int i = 0; i < 3; i++) {
		float a = rnd() * 6.2831853, rad = sqrt(rnd()) * 24.0 * F.Size.y / 1080.0 + 1.0;
		ivec2 q = back + ivec2(round(vec2(cos(a), sin(a)) * rad));
		if (!similar(q, guide, N, was)) continue;
		Res r = RS[resAt(q, 1 - cur)];
		float M = min(resM(r), MAX_M), p = r.W > 0.0 ? luma(target(r, P, N, d, dist)) : 0.0;
		uint before = o.r.Sel ^ o.r.UV ^ o.r.Prim;
		add(o, r, p, p * r.W * M, M);
		if ((o.r.Sel ^ o.r.UV ^ o.r.Prim) != before) { fresh = false; kept = false; }
	}

	// ---- Light of the chosen one ----
	W = weightOf(o);
	vec3 E = vec3(0.0);
	if (W > 0.0) {
		vec3 Le = target(o.r, P, N, d, dist);
		vec3 vis = fresh ? visNow : visibleLight(O, P, N, d, dist);
		if (max3(vis) > 0.0) {
			if ((o.r.Sel & RES_SKY) == 0u) {
				EmissiveLight el = EL[I[o.r.Sel & 0xFFFFFFu].Light];
				if (el.Uniform < 0.5) {
					query.inst = int(o.r.Sel & 0xFFFFFFu); query.prim = int(o.r.Prim); query.bary = unpackUnorm2x16(o.r.UV); query.cone = 0.01; query.from = P; query.value = vec3(0.0);
					executeCallableEXT(I[query.inst].Group, 2);
					Le *= query.value / max(el.Radiance, 1e-6);
				}
			}
			E = Le * vis * (W * kd / PI);
		}
		else if (kept && !fresh) { keepW = 0.0; keepM = 1.0; }   // something is in the way now
	}
	RS[at] = Res(resSel(keep, min(keepM, MAX_M)), keep.Prim, keep.UV, keepW);
	imageStore(uImg[IMG_DIFF], px, imageLoad(uImg[IMG_DIFF], px) + vec4(safe(E), 0.0));
}
)GLSL";

	// Opacity micromaps: what every small piece of a triangle is (2 bits: 0 transparent, 1 opaque, 3 ask the material).
	// One invocation per piece, the graph of the material decides
	inline const char* kRaygenOpacity = R"GLSL(
layout(set = 0, binding = 21, scalar) buffer OmmOutB { uint OD[]; };
layout(set = 0, binding = 22, scalar) readonly buffer OmmInB { uint OInst, OLevel, OBlend, OPad; uint OPrim[]; };
uint evenBits(uint x) { x &= 0x55555555u; x = (x | (x >> 1)) & 0x33333333u; x = (x | (x >> 2)) & 0x0f0f0f0fu; x = (x | (x >> 4)) & 0x00ff00ffu; x = (x | (x >> 8)) & 0x0000ffffu; return x; }
uint prefixEor(uint x) { x ^= x >> 1; x ^= x >> 2; x ^= x >> 4; x ^= x >> 8; return x; }
// Corners (barycentrics of the vertices 1 and 2) of a piece, in the order of the specification
void pieceOf(uint index, uint level, out vec2 a, out vec2 b, out vec2 c) {
	uint b0 = evenBits(index), b1 = evenBits(index >> 1);
	uint fx = prefixEor(b0), fy = prefixEor(b0 & ~b1);
	uint t = fy ^ b1;
	uint iu = (fx & ~t) | (b0 & ~t) | (~b0 & ~fx & t);
	uint iv = fy ^ b0;
	uint iw = (~fx & ~t) | (b0 & ~t) | (~b0 & fx & t);
	uint mask = (1u << level) - 1u;
	iu &= mask; iv &= mask; iw &= mask;
	bool upright = ((iu ^ iv ^ iw) & 1u) != 0u;
	if (!upright) { iu++; iv++; }
	float s = exp2(-float(level)), d = upright ? s : -s;
	a = vec2(iu, iv) * s;
	b = a + vec2(d, 0.0);
	c = a + vec2(0.0, d);
}
void main() {
	uint micro = gl_LaunchIDEXT.x, tri = gl_LaunchIDEXT.y;
	vec2 a, b, c;
	pieceOf(micro, OLevel, a, b, c);
	float lo = 1.0, hi = 0.0;
	const int N = 6;
	for (int y = 0; y <= N; y++) for (int x = 0; x + y <= N; x++) {
		vec2 w = vec2(x, y) / float(N);
		query.inst = int(OInst); query.prim = int(OPrim[tri]); query.bary = a * (1.0 - w.x - w.y) + b * w.x + c * w.y;
		query.cone = 1e-7; query.from = vec3(0.0); query.value = vec3(0.0);
		executeCallableEXT(I[OInst].Group, 2);
		lo = min(lo, query.from.x);
		hi = max(hi, query.from.x);
	}
	// (the same limits as the any hit shaders)
	uint state = OBlend != 0u ? (lo >= 0.999 ? 1u : hi <= 0.001 ? 0u : 3u) : (lo >= 0.55 ? 1u : hi < 0.45 ? 0u : 3u);
	uint words = max((1u << (2u * OLevel)) / 16u, 1u);
	if (state != 0u) atomicOr(OD[tri * words + micro / 16u], state << ((micro & 15u) * 2u));
}
)GLSL";

	// Light paths from the lights: polished surfaces until a rough one
	inline const char* kRaygenCaustics = R"GLSL(
void deposit(Surf s, vec3 power) {
	uint i = atomicAdd(PH[PHOTON_CELLS * 2u], 1u);
	if (i >= uint(F.Caustic.z) * 2u) return;
	uint cell = photonCell(ivec3(floor(s.P * F.Caustic.y)));
	uint next = atomicExchange(PH[cell * 2u], i + 1u);
	atomicAdd(PH[cell * 2u + 1u], 1u);
	ivec3 b0 = ivec3(floor((s.P - F.Caustic.x) * F.Caustic.y * 0.125)), b1 = ivec3(floor((s.P + F.Caustic.x) * F.Caustic.y * 0.125));
	for (int z = b0.z; z <= b1.z; z++) for (int y = b0.y; y <= b1.y; y++) for (int x = b0.x; x <= b1.x; x++) {
		uint b = photonBlock(ivec3(x, y, z)), word = PHOTON_CELLS * 2u + 4u + (b >> 5), bit = 1u << (b & 31u);
		if ((PH[word] & bit) == 0u) atomicOr(PH[word], bit);
	}
	power = min(power, vec3(60000.0));
	PB[i] = Photon(s.P, packHalf2x16(power.rg), packHalf2x16(vec2(power.b, 0.0)), packDir(s.V), packDir(s.Ng), next);
}
vec2 diskOf(vec2 u) { float r = sqrt(u.x), a = 2.0 * PI * u.y; return r * vec2(cos(a), sin(a)); }
// Direction from a point to a sphere (anywhere from inside); solid angle it was chosen from
vec3 towards(vec3 o, vec4 sphere, vec2 u, out float solid) {
	vec3 v = sphere.xyz - o;
	float d = length(v), cosMax = -1.0;
	bool outside = d > sphere.w * 1.0001;
	if (outside) cosMax = sqrt(max(1.0 - sphere.w * sphere.w / (d * d), 0.0));
	solid = 2.0 * PI * (outside ? sphere.w * sphere.w / (d * d) / (1.0 + cosMax) : 2.0);
	vec3 axis = v / max(d, 1e-6), t, b;
	if (d < 1e-5) axis = vec3(0.0, 1.0, 0.0);
	basis(axis, t, b);
	float c = mix(1.0, cosMax, u.x), st = sqrt(max(1.0 - c * c, 0.0)), a = 2.0 * PI * u.y;
	return normalize(axis * c + (t * cos(a) + b * sin(a)) * st);
}
void main() {
	uint id = gl_LaunchIDEXT.x, frame = uint(F.Accum.x) + uint(F.Counts.w) * 65536u;
	gPixelSeed = hashU(id + 0x51ED270Bu);
	gIndex = frame;
	gDim = 0u;
	// Evenly spread over the frame (R3 sequence)
	uvec3 q = id * uvec3(3518319155u, 2882110346u, 2360945575u) + uvec3(hashU(frame * 3u + 1u), hashU(frame * 3u + 2u), hashU(frame * 3u + 3u));
	vec3 x = vec3(q >> 8) / 16777216.0;
	int lo = 0, hi = int(F.Caustic2.x) - 1;
	while (lo < hi) { int mid = (lo + hi) >> 1; if (CP[mid].Pick.x < x.x) lo = mid + 1; else hi = mid; }
	CausticPair cp = CP[lo];
	vec4 sphere = cp.Sphere;
	int target = cp.Ids.y;
	vec3 o, d, T = vec3(1.0 / cp.Pick.y);   // power x photons
	float range = 0.0, travelled = 0.0;
	vec4 u = rnd4();
	if (cp.Ids.x >= 0) {
		Light l = L[cp.Ids.x];
		int type = int(l.DirType.w);
		if (type == 0) {
			d = normalize(l.DirType.xyz);
			vec3 t, b;
			basis(d, t, b);
			float c = mix(1.0, F.Params.y, u.x), st = sqrt(max(1.0 - c * c, 0.0)), a = 2.0 * PI * u.y;
			d = normalize(d * c + (t * cos(a) + b * sin(a)) * st);
			basis(d, t, b);
			vec2 k = diskOf(x.yz) * sphere.w;
			o = sphere.xyz + t * k.x + b * k.y - d * (500.0 + sphere.w);
			T *= l.Color.rgb * (l.Color.w * PI * sphere.w * sphere.w);
		}
		else {
			range = max(l.PosRange.w, 1e-3);
			o = l.PosRange.xyz;
			vec3 axis = normalize(sphere.xyz - o + vec3(0.0, 1e-6, 0.0)), t, b;
			basis(axis, t, b);
			vec2 k = diskOf(u.xy) * min(F.Params.z, distance(sphere.xyz, o) * 0.5);
			o += t * k.x + b * k.y;
			float solid;
			d = towards(o, sphere, x.yz, solid);
			T *= l.Color.rgb * (l.Color.w * solid / max(range * range * 0.01, 1.0));
			if (type == 2) {
				float c = clamp((dot(d, normalize(l.DirType.xyz)) - l.Cone.y) / max(l.Cone.x - l.Cone.y, 1e-4), 0.0, 1.0);
				T *= c * c * (3.0 - 2.0 * c);
			}
			if (l.Axis.w > 0.0) { o += d * l.Axis.w; travelled = l.Axis.w; }
		}
	}
	else if (cp.Ids.x == -1) {
		// The bright part of the sky: one direction out of a few
		float sum = 0.0, chosen = 0.0;
		vec3 Lx = vec3(0.0);
		uint h = hashCombine(gPixelSeed, frame);
		d = vec3(0.0, -1.0, 0.0);
		for (int k = 0; k < 8; k++) {
			vec4 v;
			for (int j = 0; j < 4; j++) { h = hashU(h + 0x9e3779b9u); v[j] = float(h >> 8) / 16777216.0; }
			float pdf;
			vec3 e = envSample(v.xy, v.zw, pdf);
			if (pdf <= 0.0) continue;
			vec3 c = envSky(e, 0.0);
			c *= 1.0 - causticLimit(c);
			float w = luma(c) / pdf;
			if (w <= 0.0) continue;
			sum += w;
			h = hashU(h + 1u);
			if (float(h >> 8) / 16777216.0 * sum <= w) { chosen = w; Lx = c / pdf; d = -e; }
		}
		if (chosen <= 0.0) return;
		vec3 t, b;
		basis(d, t, b);
		vec2 k = diskOf(x.yz) * sphere.w;
		o = sphere.xyz + t * k.x + b * k.y - d * (500.0 + sphere.w);
		T *= Lx * (sum / (8.0 * chosen) * PI * sphere.w * sphere.w);
	}
	else {
		vec4 v = rnd4();
		int a = 0, z = F.Counts.y - 1;
		while (a < z) { int mid = (a + z) >> 1; if (EL[mid].Cdf < v.x) a = mid + 1; else z = mid; }
		if (cp.Ids.z > 0) a = cp.Ids.z - 1;      // (the pair already chose it)
		EmissiveLight el = EL[a];
		if (cp.Ids.z > 0) el.Prob = 1.0;
		if (el.Instance == target) return;
		Instance ins = I[el.Instance];
		int tl = 0, th = int(el.Triangles) - 1;
		while (tl < th) { int mid = (tl + th) >> 1; if (ins.Cdf.c[mid] < v.y) tl = mid + 1; else th = mid; }
		vec3 p0, p1, p2;
		emissiveTriangle(ins, tl, p0, p1, p2);
		float r = sqrt(v.z);
		vec2 b = vec2(r * (1.0 - v.w), r * v.w);
		o = p0 * (1.0 - b.x - b.y) + p1 * b.x + p2 * b.y;
		vec3 n = cross(p1 - p0, p2 - p0);
		float area = 0.5 * length(n), solid;
		float tri = ins.Cdf.c[tl] - (tl > 0 ? ins.Cdf.c[tl - 1] : 0.0);
		if (area <= 0.0 || tri <= 0.0) return;
		n = normalize(n);
		d = towards(o, sphere, x.yz, solid);
		vec3 Le = el.Color;
		if (el.Uniform < 0.5) {
			query.inst = el.Instance; query.prim = tl; query.bary = b; query.cone = 0.01; query.from = sphere.xyz; query.value = vec3(0.0);
			executeCallableEXT(ins.Group, 2);
			Le = query.value;
		}
		Le *= F.Params.w;
		T *= Le * ((1.0 - causticLimit(Le)) * abs(dot(n, d)) * solid * area / (el.Prob * tri));
		o = offsetRay(o, dot(n, d) > 0.0 ? n : -n);
	}
	if (max3(T) <= 0.0) return;

	bool started = false, inside = false;
	vec3 sigma = vec3(0.0);
	for (int seg = 0; seg < 12; seg++) {
		trace(o, d, RAY_TRANSMISSION | RAY_SINGULAR, 0.002, 0.002, false, false);
		if (payload.t < 0.0) return;
		travelled += payload.t;
		if (range > 0.0 && travelled > range) return;
		if (inside) T *= exp(-sigma * payload.t);
		Surf s = unpackSurface(payload, o, d);
		if (!started && s.inst != target) {
			// Straight through windows and transparent surfaces, like the shadow rays
			if (s.trans < 0.5 || (s.refr && (isCaster(s.inst) || (F.Quality.z & FLAG_TINTED_SHADOWS) == 0))) return;
			T *= s.base * s.trans * (1.0 - schlick(s.F0, s.f90, clamp(dot(s.N, s.V), 0.0, 1.0)));
			o = offsetRay(s.P, -s.Ng);
			continue;
		}
		lobeProbabilities(s);
		if (started && s.pD + s.pX + s.pL > 0.02) {
			vec3 power = T;
			if (range > 0.0) { float k = travelled / range; k = clamp(1.0 - k * k * k * k, 0.0, 1.0); power *= k * k; }
			deposit(s, power);
		}
		Sample sm = sampleBsdf(s, rnd4());
		if (!sm.ok) return;
		bool refracted = sm.lobe == LOBE_TRANSMIT && s.refr, straight = sm.lobe == LOBE_STRAIGHT;
		if (!refracted && !straight && !(sm.lobe == LOBE_SPECULAR && s.rough <= 0.25)) return;
		if (!straight) started = true;
		T *= sm.weight;
		if (refracted) {
			inside = s.front && max3(s.volA + s.volS) > 0.0;
			sigma = s.volA + s.volS;
		}
		o = offsetRay(s.P, sm.lobe == LOBE_SPECULAR ? s.Ng : -s.Ng);
		d = sm.L;
		if (max3(T) <= 0.0) return;
	}
}
)GLSL";

	// Feeds the radiance cache: one path for every 5 x 5 pixels
	inline const char* kRaygenCache = R"GLSL(
void main() {
	uint frame = uint(F.Accum.x);
	uint r = hashCombine(hashU(gl_LaunchIDEXT.x + gl_LaunchIDEXT.y * 65537u), frame);
	r = hashU(r);
	ivec2 px = ivec2(gl_LaunchIDEXT.xy) * 5 + ivec2(r % 5u, (r / 5u) % 5u);
	gPixelSeed = hashU(uint(px.x) + uint(px.y) * 65537u + 0xA511E9B3u);
	gIndex = frame;
	gDim = 0u;
	vec3 o, d;
	cameraRay(vec2(px) + 0.5, vec4(0.5), o, d);
	const int MAXV = 4;
	uint entry[MAXV];
	vec3 weight[MAXV], light[MAXV];
	int n = 0;
	float lastPdf = -1.0, lastCategory = 1.0;
	vec3 lastP = o;
	float cone = F.PixelCone.x, spread = F.PixelCone.y;
	uint kind = RAY_CAMERA;
	bool scattered = false, suppress = false, focused = false;
	for (int seg = 0; seg < 8 && n < MAXV + 1; seg++) {
		trace(o, d, kind | (uint(seg) << 8), cone, spread, seg == 0, false);
		if (payload.t < 0.0) {
			if (!suppress) {
				vec3 c = envSky(d, 0.0) * F.EnvDist.w;
				float w = focused && F.EnvDist.z > 0.0 ? causticLimit(c) : 1.0;
				if (lastPdf > 0.0 && F.EnvDist.z > 0.0) w *= powerHeuristic(lastPdf, envPdf(d) * lastCategory);
				for (int i = 0; i < n; i++) light[i] += clampLuma(safe(weight[i] * c * w), 32.0 * F.Adapt2.y);
			}
			break;
		}
		Surf s = unpackSurface(payload, o, d);
		cone += spread * payload.t;
		if (max3(s.emission) > 0.0 && !suppress && (F.Quality.z & FLAG_NO_EMISSIVE_LIGHT) == 0) {
			float w = F.Params.w;
			if (focused) w *= causticLimit(s.emission * F.Params.w);
			if (lastPdf > 0.0) { float lp = emissivePdf(s.inst, s.prim, lastP, s.P) * lastCategory; if (lp > 0.0) w *= powerHeuristic(lastPdf, lp); }
			for (int i = 0; i < n; i++) light[i] += clampLuma(safe(weight[i] * s.emission * w), 32.0 * F.Adapt2.y);
		}
		bool store = cacheable(s);
		// The rest of the path is what the cache already knows (more bounces for free)
		if (n >= 2 && store && n >= MAXV - 1) {
			vec3 L;
			if (cacheGet(s.P, s.Ng, L)) { for (int i = 0; i < n; i++) light[i] += safe(weight[i] * L); break; }
		}
		if (n >= MAXV) break;
		if (store) {
			entry[n] = cacheInsert(s.P, s.Ng);
			weight[n] = vec3(1.0);
			light[n] = vec3(0.0);
			n++;
		}
		lobeProbabilities(s);
		vec4 u = rnd4();
		float category = 1.0;
		Jobs J;
		bool caster = causticsOn() && isCaster(s.inst), focus = caster && scattered && focuses(s);
		gFocusing = focus;
		directLight(s, false, J, category);
		pickJob(J);
		if (n > 0) {
			vec3 cD, cS;
			gatherCaustics(s, cD, cS);
			if (max3(cD + cS) > 0.0) for (int i = 0; i < n; i++) light[i] += clampLuma(safe(weight[i] * (cD + cS)), 32.0 * F.Adapt2.y);
		}
		Sample sm = sampleBsdf(s, u);
		vec3 P = s.P, Ng = s.Ng, nD, nS;
		bool through = sm.lobe == LOBE_TRANSMIT || sm.lobe == LOBE_STRAIGHT;
		bool refr = s.refr;
		float rough = s.rough;
		if (J.n > 0) {
			traceJobs(J, P, Ng, nD, nS);
			for (int i = 0; i < n; i++) light[i] += clampLuma(safe(weight[i] * (nD + nS)), 32.0 * F.Adapt2.y);
		}
		if (!sm.ok || sm.lobe == LOBE_SUBSURFACE) break;
		for (int i = 0; i < n; i++) weight[i] *= sm.weight;
		if (n > 0) {
			float q = clamp(max3(weight[0]), 0.1, 1.0);
			if (rnd4().x > q) break;
			for (int i = 0; i < n; i++) weight[i] /= q;
		}
		o = offsetRay(P, through || sm.lobe == LOBE_TRANSLUCENT ? -Ng : Ng);
		d = sm.L;
		if (sm.lobe != LOBE_STRAIGHT) { lastP = P; lastCategory = category; }
		if (through) { if (sm.lobe == LOBE_TRANSMIT) { lastPdf = -1.0; if (refr && scattered) { if (caster) { focused = true; suppress = false; } else if ((F.Quality.z & FLAG_TINTED_SHADOWS) != 0 && !focused) suppress = true; } } }
		else {
			lastPdf = sm.delta ? -1.0 : sm.pdf;
			focused = sm.lobe == LOBE_SPECULAR && focus;
			if (!sm.delta) { suppress = false; scattered = scattered || rough > 0.25 || sm.lobe == LOBE_DIFFUSE; spread = max(spread, sm.lobe == LOBE_DIFFUSE ? 0.25 : rough * rough * 0.5); }
		}
		kind = through ? RAY_TRANSMISSION : sm.lobe == LOBE_SPECULAR ? RAY_REFLECTION | RAY_GLOSSY : RAY_REFLECTION | RAY_DIFFUSE;
	}
	for (int i = 0; i < n; i++) if (entry[i] != CACHE_NONE) cacheAdd(entry[i], light[i], rnd4());
}
)GLSL";

	// ============================================================================
	// COMPUTE
	// ============================================================================

	// Skinned meshes: current pose to a vertex buffer
	inline const char* kSkin = R"GLSL(
#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
layout(local_size_x = 64) in;
struct Vertex { vec3 P; vec3 N; vec2 UV; vec3 T; vec3 B; int E; };
struct BoneVertex { ivec4 ID; vec4 W; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer Src { Vertex v[]; };
layout(buffer_reference, scalar, buffer_reference_align = 4) writeonly buffer Dst { Vertex v[]; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer BoneV { BoneVertex v[]; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer Bones { mat4 m[]; };
layout(push_constant, scalar) uniform Push { Src src; Dst dst; BoneV bv; Bones bones; uint count; } P;
void main() {
	uint i = gl_GlobalInvocationID.x;
	if (i >= P.count) return;
	Vertex v = P.src.v[i];
	BoneVertex b = P.bv.v[i];
	if (b.W.x + b.W.y + b.W.z + b.W.w > 0.0) {
		mat4 m = b.W.x * P.bones.m[b.ID.x] + b.W.y * P.bones.m[b.ID.y] + b.W.z * P.bones.m[b.ID.z] + b.W.w * P.bones.m[b.ID.w];
		mat3 nm = transpose(inverse(mat3(m)));
		v.P = (m * vec4(v.P, 1.0)).xyz;
		v.N = nm * v.N; v.T = nm * v.T; v.B = nm * v.B;
	}
	P.dst.v[i] = v;
}
)GLSL";

	// Rays of a kind through the scene and nothing else (inline, everything opaque): what the traversal costs.
	// A.x kind (0 camera, 1 diffuse bounce, 2 shadow), A.y cull mask
	inline const char* kProbe = R"GLSL(
layout(local_size_x = 8, local_size_y = 4) in;
layout(set = 0, binding = 10, scalar) buffer CounterB { uint Cnt[32]; };
layout(push_constant) uniform Push { ivec4 A; vec4 B; } P;
bool probeRay(vec3 o, vec3 d, float tmax, uint flags, out float t, out vec3 n) {
	rayQueryEXT q;
	rayQueryInitializeEXT(q, uScene, flags | gl_RayFlagsOpaqueEXT, uint(P.A.y), o, 0.0, d, tmax);
	rayQueryProceedEXT(q);
	t = -1.0;
	if (rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT) return false;
	t = rayQueryGetIntersectionTEXT(q, true);
	Instance i = I[rayQueryGetIntersectionInstanceCustomIndexEXT(q, true)];
	uvec3 idx = i.Indices.i[rayQueryGetIntersectionPrimitiveIndexEXT(q, true)];
	vec3 p0 = i.Vertices.v[idx.x].P, p1 = i.Vertices.v[idx.y].P, p2 = i.Vertices.v[idx.z].P;
	n = normalize(mat3(i.Model) * cross(p1 - p0, p2 - p0));
	if (dot(n, d) > 0.0) n = -n;
	return true;
}
void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	// Where the rays start: the surfaces of the last image (nothing to trace before)
	vec4 g = imageLoad(uImg[IMG_GUIDE0 + (F.Counts.w & 1)], px);
	vec3 d = pixelRay(vec2(px) + 0.5 + F.Jitter.xy), o = F.CamPos.xyz, n = vec3(0.0, 1.0, 0.0);
	float t, tmax = 1e7;
	uint h = hashU(uint(px.x) + uint(px.y) * 65537u + uint(F.Accum.x) * 7919u);
	if (P.A.x > 0) {
		if (g.w <= 0.0) return;
		vec3 N = guideNormal(g);
		o += d * g.z + N * max(g.z * 3e-4, 2e-4);
		h = hashU(h + 1u); float x = float(h >> 8) / 16777216.0;
		h = hashU(h + 1u); float y = float(h >> 8) / 16777216.0;
		vec3 a, b;
		basis(N, a, b);
		if (P.A.x == 1) { float r = sqrt(x), p = 6.2831853 * y; d = normalize(a * (r * cos(p)) + b * (r * sin(p)) + N * sqrt(1.0 - x)); }
		else {
			d = F.Counts.x > 0 && int(L[0].DirType.w) == 0 ? normalize(-L[0].DirType.xyz) : normalize(vec3(0.3, 1.0, 0.2));
			d = normalize(d + (a * (x - 0.5) + b * (y - 0.5)) * 0.01);
		}
	}
	bool hit = probeRay(o, d, tmax, P.A.x == 2 ? gl_RayFlagsTerminateOnFirstHitEXT : gl_RayFlagsNoneEXT, t, n);
	// (so that nothing is optimized away)
	if (hit && t + n.x < -1e8) atomicAdd(Cnt[31], 1u);
}
)GLSL";

	inline const char* kComputeHeader = R"GLSL(
layout(local_size_x = 8, local_size_y = 8) in;
layout(push_constant) uniform Push { ivec4 A; vec4 B; } P;
const int CUR = 0;
ivec2 clampPx(ivec2 p) { return clamp(p, ivec2(0), ivec2(F.Size.xy) - 1); }
)GLSL";

	// Evidence that the light changed, every 2 x 2 pixels: sums of (sample - slow history) and
	// (fast - slow history), variance and number of pixels of the same object
	inline const char* kDetect = R"GLSL(
float comp(vec3 c) { float l = luma(c); return l / (1.0 + l); }
void main() {
	ivec2 id = ivec2(gl_GlobalInvocationID.xy), base = id * 2;
	if (any(greaterThanEqual(base + 1, ivec2(F.Size.xy)))) return;
	int cur = P.A.x, prev = 1 - cur;
	float identity = imageLoad(uImg[IMG_GUIDE0 + cur], base).w;
	vec4 D = vec4(0.0), S = vec4(0.0);
	if (identity > 0.0) for (int i = 0; i < 4; i++) {
		ivec2 q = base + ivec2(i & 1, i >> 1);
		if (i > 0 && imageLoad(uImg[IMG_GUIDE0 + cur], q).w != identity) continue;
		vec2 uv = (vec2(q) + 0.5) * F.Size.zw + imageLoad(uImg[IMG_MOTION], q).xy;
		ivec2 o = ivec2(floor(uv * F.Size.xy));
		if (any(lessThan(o, ivec2(0))) || any(greaterThanEqual(o, ivec2(F.Size.xy)))) continue;
		if (imageLoad(uImg[IMG_GUIDE0 + prev], o).w != identity) continue;
		vec4 st = imageLoad(uImg[IMG_STAT0 + prev], o);
		float fd = imageLoad(uImg[IMG_FASTD0 + prev], o).a, fs = imageLoad(uImg[IMG_FASTS0 + prev], o).a;
		D += vec4(comp(imageLoad(uImg[IMG_DIFF], q).rgb) - st.x, fd - st.x, max(st.y - st.x * st.x, 0.0), 1.0);
		S += vec4(comp(imageLoad(uImg[IMG_SPEC], q).rgb) - st.z, fs - st.z, max(st.w - st.z * st.z, 0.0), 1.0);
	}
	imageStore(uImg[IMG_CHANGED], id, D);
	imageStore(uImg[IMG_CHANGES], id, S);
}
)GLSL";

	// The same over tiles of 16 x 16 pixels (below the fine sums in the same images): small changes
	// that the noise hides in a few pixels. A tile speaks for the object in its middle
	inline const char* kDetectTiles = R"GLSL(
void main() {
	ivec2 id = ivec2(gl_GlobalInvocationID.xy);
	ivec2 hs = ivec2(F.Size.xy) >> 1;
	if (any(greaterThanEqual(id * 8, hs))) return;
	float identity = imageLoad(uImg[IMG_GUIDE0 + P.A.x], min(id * 16 + 8, ivec2(F.Size.xy) - 1)).w;
	vec4 D = vec4(0.0), S = vec4(0.0);
	if (identity > 0.0) for (int y = 0; y < 8; y++)
		for (int x = 0; x < 8; x++) {
			ivec2 q = id * 8 + ivec2(x, y);
			if (any(greaterThanEqual(q, hs)) || imageLoad(uImg[IMG_GUIDE0 + P.A.x], q * 2).w != identity) continue;
			D += imageLoad(uImg[IMG_CHANGED], q);
			S += imageLoad(uImg[IMG_CHANGES], q);
		}
	imageStore(uImg[IMG_CHANGED], id + ivec2(0, hs.y), D);
	imageStore(uImg[IMG_CHANGES], id + ivec2(0, hs.y), S);
}
)GLSL";

	// Temporal reprojection + moments. A.x frame parity, A.y history valid, A.z max history, A.w spec max history
	inline const char* kTemporal = R"GLSL(
// History of the same surface: identity, orientation and position must agree
bool taps(vec2 uv, vec4 guide, vec3 expected, int gPrev, out vec4 w, out ivec2 base) {
	vec2 p = uv * F.Size.xy - 0.5;
	base = ivec2(floor(p));
	vec2 f = p - vec2(base);
	w = vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);
	vec3 n = guideNormal(guide);
	float dist = distance(expected, F.PrevCamPos.xyz);
	// How far the surface is from the plane of the pixel: independent of the viewing angle
	float tolerance = max(0.004 * dist, 0.004);
	for (int i = 0; i < 4; i++) {
		ivec2 q = base + ivec2(i & 1, i >> 1);
		if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ivec2(F.Size.xy)))) { w[i] = 0.0; continue; }
		if ((F.Quality.z & FLAG_REJECT) == 0) continue;
		vec4 g = imageLoad(uImg[gPrev], q);
		bool ok;
		if ((F.Quality.z & FLAG_IDS) != 0) {
			if (g.w != guide.w) ok = false;
			else if (guide.w < 0.6) ok = true;
			else if (fract(guide.w) > 0.1) ok = abs(g.z - dist) < 0.1 * dist + 0.02 && dot(guideNormal(g), n) > 0.5;   // behind glass, in a mirror: no plane
			else {
				// Orthographic views: distances along parallel rays, no reconstruction
				vec3 pq = F.CamPos.w > 0.5 ? expected : F.PrevCamPos.xyz + prevPixelRay(vec2(q) + 0.5) * g.z;
				float off = abs(dot(pq - expected, guideNormal(g)));
				ok = off < tolerance * 2.0 && dot(guideNormal(g), n) > 0.5;
			}
		}
		else ok = abs(g.z - dist) <= 0.05 * dist + 0.02 && dot(guideNormal(g), n) >= 0.7 && (guide.w > 0.5) == (g.w > 0.5);
		if (!ok) w[i] = 0.0;
	}
	float sum = w.x + w.y + w.z + w.w;
	if (sum < 0.01) return false;
	w /= sum;
	return true;
}
vec4 fetch(int img, ivec2 base, vec4 w) {
	return imageLoad(uImg[img], clampPx(base)) * w.x + imageLoad(uImg[img], clampPx(base + ivec2(1, 0))) * w.y +
		imageLoad(uImg[img], clampPx(base + ivec2(0, 1))) * w.z + imageLoad(uImg[img], clampPx(base + ivec2(1, 1))) * w.w;
}
float comp(vec3 c) { float l = luma(c); return l / (1.0 + l); }

// Is the old light still there? Differences with the slow history, pixel by pixel (texture and
// shading do not count), summed over some pixels. x: the slow history is no longer valid, y: nor the fast one
vec2 changeTest(vec4 sum, float least, float lenSlow, vec2 visible) {
	float n = sum.w;
	if (n < least) return vec2(0.0);
	float dNow = abs(sum.x) / n, dFast = abs(sum.y) / n, dLate = abs(sum.x - sum.y) / n, var = sum.z / n + 1e-5;
	float one = sqrt(var / n);                                                    // standard error of this frame
	float zNow = dNow / (one * sqrt(1.0 + 1.0 / lenSlow));                        // reacts in the same frame
	float zFast = lenSlow > 8.0 ? dFast / (one * sqrt(1.0 / 9.0 + 1.0 / lenSlow)) : 0.0;   // sees small changes (9: samples behind an average with weight 0.2)
	float zLate = dLate / (one * sqrt(1.0 + 1.0 / 9.0));
	vec2 z = smoothstep(vec2(F.Filter.x), vec2(F.Filter.x + F.Filter.y), vec2(max(zNow, zFast), zLate));
	return z * smoothstep(vec2(visible.x), vec2(visible.y), vec2(max(dNow, dFast), dLate));
}
vec2 lightChanged(ivec2 px, vec4 guide, int img, float lenSlow) {
	ivec2 c = px >> 1;
	ivec2 hs = ivec2(F.Size.xy) >> 1;
	vec4 sum = vec4(0.0);
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++) {
			ivec2 q = c + ivec2(x, y);
			if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, hs))) continue;
			if (imageLoad(uImg[IMG_GUIDE0 + P.A.x], q * 2).w != guide.w) continue;
			sum += imageLoad(uImg[img], q);
		}
	vec2 fine = changeTest(sum, 6.0, lenSlow, vec2(0.008, 0.03));
	// Tiles around the pixel
	vec2 tp = (vec2(px) + 0.5) / 16.0 - 0.5;
	ivec2 tb = ivec2(floor(tp)), ts = (hs + 7) / 8;
	vec2 f = tp - vec2(tb);
	sum = vec4(0.0);
	for (int i = 0; i < 4; i++) {
		ivec2 q = tb + ivec2(i & 1, i >> 1);
		if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ts))) continue;
		if (imageLoad(uImg[IMG_GUIDE0 + P.A.x], min(q * 16 + 8, ivec2(F.Size.xy) - 1)).w != guide.w) continue;
		sum += imageLoad(uImg[img], q + ivec2(0, hs.y)) * ((i & 1) == 0 ? 1.0 - f.x : f.x) * ((i >> 1) == 0 ? 1.0 - f.y : f.y);
	}
	return max(fine, changeTest(sum, 48.0, lenSlow, vec2(0.004, 0.012)));
}

void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	int cur = P.A.x, prev = 1 - cur;
	vec4 d = imageLoad(uImg[IMG_DIFF], px), s = imageLoad(uImg[IMG_SPEC], px);
	vec4 guide = imageLoad(uImg[IMG_GUIDE0 + cur], px);
	vec4 motion = imageLoad(uImg[IMG_MOTION], px);
	float rough = guide.y;
	vec4 dh = vec4(d.rgb, 1.0), sh = vec4(s.rgb, 1.0);
	vec2 ld = vec2(luma(d.rgb), luma(d.rgb) * luma(d.rgb)), ls = vec2(luma(s.rgb), luma(s.rgb) * luma(s.rgb));
	vec4 mom = vec4(ld, ls);
	float cd = comp(d.rgb), cs = comp(s.rgb);
	vec4 stat = vec4(cd, cd * cd, cs, cs * cs);
	vec4 fastD = vec4(d.rgb, cd), fastS = vec4(s.rgb, cs);
	bool direct = (F.Quality.z & FLAG_DIRECT) != 0;
	vec4 sun = direct ? vec4(imageLoad(uImg[IMG_SUN], px).rgb, 1.0) : vec4(0.0);
	if (guide.w > 0.0 && P.A.y != 0 && (F.Quality.z & FLAG_TEMPORAL) != 0) {
		bool follow = (F.Quality.z & FLAG_REPROJECT) != 0;
		if (!follow) motion.xy = vec2(0.0);
		vec2 uv = (vec2(px) + 0.5) * F.Size.zw + motion.xy;
		// Where this surface point was
		vec3 here = F.CamPos.xyz + pixelRay(vec2(px) + 0.5) * guide.z;
		vec3 was = F.PrevCamPos.xyz + prevPixelRay(uv * F.Size.xy) * motion.z;
		vec4 w; ivec2 base;
		if (taps(uv, guide, was, IMG_GUIDE0 + prev, w, base)) {
			vec4 hd = fetch(IMG_DHIST0 + prev, base, w);
			vec4 hm = fetch(IMG_MOM0 + prev, base, w);
			vec4 hst = fetch(IMG_STAT0 + prev, base, w);
			vec4 hf = fetch(IMG_FASTD0 + prev, base, w);
			float len = min(hd.a + 1.0, float(P.A.z));
			if (fract(guide.w) > 0.1) {
				// Its movement is only known roughly
				vec3 m1 = vec3(0.0), m2 = vec3(0.0);
				for (int y = -2; y <= 2; y++)
					for (int x = -2; x <= 2; x++) {
						vec3 c = imageLoad(uImg[IMG_DIFF], clampPx(px + ivec2(x, y))).rgb;
						c = c / (1.0 + max3(c));
						m1 += c; m2 += c * c;
					}
				m1 /= 25.0;
				vec3 sd = sqrt(max(m2 / 25.0 - m1 * m1, vec3(0.0))) * 0.6;
				vec3 h = clamp(hd.rgb / (1.0 + max3(hd.rgb)), m1 - sd, m1 + sd);
				hd.rgb = h / max(1.0 - max3(h), 1e-3);
			}
			vec2 change = vec2(0.0);
			if ((F.Quality.z & FLAG_ANTILAG) != 0) {
				change = lightChanged(px, guide, IMG_CHANGED, hd.a);
				// The old light goes, what was seen in the last frames stays
				hd.rgb = mix(hd.rgb, hf.rgb, change.x);
				len = mix(mix(len, min(len, 3.0), change.x), min(len, 2.0), change.y);
				hst.xy = mix(hst.xy, vec2(hf.a, hf.a * hf.a + max(hst.y - hst.x * hst.x, 0.0)), change.x);
				hm.xy = mix(hm.xy, vec2(luma(hf.rgb), luma(hf.rgb) * luma(hf.rgb) + max(hm.y - hm.x * hm.x, 0.0)), change.x);
			}
			if (direct) {
				// Shadows: what is not around now is a ghost
				vec4 h = fetch(IMG_SUNH0 + prev, base, w);
				vec3 m1 = vec3(0.0), m2 = vec3(0.0);
				float n = 0.0;
				for (int y = -2; y <= 2; y++)
					for (int x = -2; x <= 2; x++) {
						ivec2 q = clampPx(px + ivec2(x, y));
						if (imageLoad(uImg[IMG_GUIDE0 + cur], q).w != guide.w) continue;
						vec3 c = imageLoad(uImg[IMG_SUN], q).rgb;
						c /= 1.0 + max3(c);
						m1 += c; m2 += c * c; n += 1.0;
					}
				m1 /= n;
				vec3 sd = sqrt(max(m2 / n - m1 * m1, vec3(0.0)));
				vec3 k = clamp(h.rgb / (1.0 + max3(h.rgb)), m1 - sd, m1 + sd);
				k /= max(1.0 - max3(k), 1e-3);
				sun.a = min(h.a + 1.0, 12.0);
				sun.rgb = mix(k, sun.rgb, 1.0 / sun.a);
			}
			float a = 1.0 / len;
			dh = vec4(mix(hd.rgb, d.rgb, a), len);
			mom.xy = mix(hm.xy, ld, max(a, 0.1));
			stat.xy = mix(hst.xy, stat.xy, a);
			fastD = mix(hf, fastD, max(a, mix(0.2, 0.5, change.y)));
			// Reflections move with what they reflect, not with the surface
			vec4 ws = w; ivec2 bs = base;
			vec2 suv = uv;
			bool ok = true;
			float cap = float(P.A.w);
			if (rough < 0.4 && follow && F.CamPos.w < 0.5 && fract(guide.w) < 0.1) {
				vec3 virt = F.CamPos.xyz + pixelRay(vec2(px) + 0.5) * (guide.z + min(s.a, 50.0) * (1.0 - rough / 0.4));
				// (a moving surface carries its reflection along)
				virt += was - here;
				vec4 pc = F.PrevViewProj * vec4(virt, 1.0);
				if (pc.w > 0.0) {
					suv = pc.xy / pc.w * 0.5 + 0.5;
					vec3 at = F.PrevCamPos.xyz + prevPixelRay(suv * F.Size.xy) * motion.z;
					// On the surface, not on the straight line of the old distance
					vec4 gv = imageLoad(uImg[IMG_GUIDE0 + prev], clampPx(ivec2(suv * F.Size.xy)));
					if (gv.w == guide.w) at = F.PrevCamPos.xyz + prevPixelRay(suv * F.Size.xy) * gv.z;
					ok = taps(suv, guide, at, IMG_GUIDE0 + prev, ws, bs);
				}
				cap = min(cap, mix(10.0, cap, rough / 0.4));
			}
			if (ok) {
				vec4 hs = fetch(IMG_SHIST0 + prev, bs, ws);
				vec4 hfs = fetch(IMG_FASTS0 + prev, bs, ws);
				vec4 sst = fetch(IMG_STAT0 + prev, bs, ws);
				vec4 sm = fetch(IMG_MOM0 + prev, bs, ws);
				// Sharp reflections: what is not in the current neighbourhood is a ghost
				if (rough < 0.35) {
					vec3 m1 = vec3(0.0), m2 = vec3(0.0);
					for (int y = -2; y <= 2; y++)
						for (int x = -2; x <= 2; x++) {
							vec3 c = imageLoad(uImg[IMG_SPEC], clampPx(px + ivec2(x, y))).rgb;
							c = c / (1.0 + max3(c));
							m1 += c; m2 += c * c;
						}
					m1 /= 25.0;
					vec3 sd = sqrt(max(m2 / 25.0 - m1 * m1, vec3(0.0))) * mix(1.0, 2.5, rough / 0.35);
					vec3 h = clamp(hs.rgb / (1.0 + max3(hs.rgb)), m1 - sd, m1 + sd);
					hs.rgb = h / max(1.0 - max3(h), 1e-3);
				}
				float lenS = min(hs.a + 1.0, cap), lateS = 0.0;
				if ((F.Quality.z & FLAG_ANTILAG) != 0) {
					vec2 changeS = rough < 0.15 ? change * 0.5 : max(change * 0.5, lightChanged(px, guide, IMG_CHANGES, hs.a));
					hs.rgb = mix(hs.rgb, hfs.rgb, changeS.x);
					lenS = mix(mix(lenS, min(lenS, 3.0), changeS.x), min(lenS, 2.0), changeS.y);
					lateS = changeS.y;
					sst.zw = mix(sst.zw, vec2(hfs.a, hfs.a * hfs.a + max(sst.w - sst.z * sst.z, 0.0)), changeS.x);
				}
				float as = 1.0 / lenS;
				sh = vec4(mix(hs.rgb, s.rgb, as), lenS);
				mom.zw = mix(sm.zw, ls, max(as, 0.1));
				stat.zw = mix(sst.zw, stat.zw, as);
				fastS = mix(hfs, fastS, max(as, mix(0.2, 0.5, lateS)));
			}
		}
	}
	if (direct) imageStore(uImg[IMG_SUNH0 + cur], px, sun);
	imageStore(uImg[IMG_STAT0 + cur], px, stat);
	imageStore(uImg[IMG_FASTD0 + cur], px, fastD);
	imageStore(uImg[IMG_FASTS0 + cur], px, fastS);
	// Variance: over time, or over the neighbourhood while the history is short
	vec2 var = max(vec2(mom.y - mom.x * mom.x, mom.w - mom.z * mom.z), vec2(0.0));
	if (min(dh.a, sh.a) < 4.0) {
		vec4 m = vec4(0.0);
		float n = 0.0;
		for (int y = -2; y <= 2; y++)
			for (int x = -2; x <= 2; x++) {
				ivec2 q = clampPx(px + ivec2(x, y));
				float a = luma(imageLoad(uImg[IMG_DIFF], q).rgb), b = luma(imageLoad(uImg[IMG_SPEC], q).rgb);
				m += vec4(a, a * a, b, b * b);
				n += 1.0;
			}
		m /= n;
		vec2 sv = max(vec2(m.y - m.x * m.x, m.w - m.z * m.z), vec2(0.0));
		if (dh.a < 4.0) var.x = max(var.x, sv.x) * 4.0 / dh.a;
		if (sh.a < 4.0) var.y = max(var.y, sv.y) * 4.0 / sh.a;
	}
	// What is filtered is an average of many frames, not one sample
	if (dh.a >= 4.0) var.x *= pow(dh.a * 0.25, -F.Filter.w);
	if (sh.a >= 4.0) var.y *= pow(sh.a * 0.25, -F.Filter.w);
	imageStore(uImg[IMG_DHIST0 + cur], px, dh);
	imageStore(uImg[IMG_SHIST0 + cur], px, sh);
	imageStore(uImg[IMG_MOM0 + cur], px, mom);
	imageStore(uImg[IMG_DFIL0], px, vec4(dh.rgb, var.x));
	imageStore(uImg[IMG_SFIL0], px, vec4(sh.rgb, var.y));
}
)GLSL";

	// Edge-avoiding wavelet filter. A.x parity, A.y step, A.z source (0/1), A.w 1 = first pass (feeds the history)
	inline const char* kAtrous = R"GLSL(
const float K5[3] = float[](0.375, 0.25, 0.0625);
const float K3[2] = float[](0.5, 0.25);
void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	int src = P.A.z, dst = 1 - src, g = IMG_GUIDE0 + P.A.x;
	vec4 c = imageLoad(uImg[IMG_DFIL0 + src], px), s = imageLoad(uImg[IMG_SFIL0 + src], px);
	vec4 guide = imageLoad(uImg[g], px);
	if (guide.w <= 0.0) { imageStore(uImg[IMG_DFIL0 + dst], px, c); imageStore(uImg[IMG_SFIL0 + dst], px, s); return; }
	vec3 n = guideNormal(guide);
	float rough = guide.y;
	float ld = luma(c.rgb), ls = luma(s.rgb);
	// Blurred variance
	float vd = 0.0, vs = 0.0;
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++) {
			float w = (x == 0 ? 0.5 : 0.25) * (y == 0 ? 0.5 : 0.25);
			ivec2 q = clampPx(px + ivec2(x, y));
			vd += imageLoad(uImg[IMG_DFIL0 + src], q).a * w;
			vs += imageLoad(uImg[IMG_SFIL0 + src], q).a * w;
		}
	float lenD = imageLoad(uImg[IMG_DHIST0 + P.A.x], px).a, lenS = imageLoad(uImg[IMG_SHIST0 + P.A.x], px).a;
	float phiD = 4.0 * sqrt(max(vd, 0.0)) + 1e-3, phiS = 4.0 * sqrt(max(vs, 0.0)) + 1e-3;
	if ((F.Quality.z & FLAG_VARIANCE) == 0) { phiD = 0.5 * ld + 1e-3; phiS = 0.5 * ls + 1e-3; }
	float specPow = mix(2048.0, 64.0, clamp(rough * 2.0, 0.0, 1.0));
	vec3 pc = F.CamPos.xyz + pixelRay(vec2(px) + 0.5) * guide.z;
	bool virt = fract(guide.w) > 0.1;   // behind glass, in a mirror
	bool planes = (F.Quality.z & FLAG_IDS) != 0 && F.CamPos.w < 0.5 && guide.w > 0.6 && !virt;
	float specReach = rough < 0.045 ? 0.0 : clamp(rough * 3.0, 0.15, 1.0);   // mirrors stay sharp
	vec4 sumD = vec4(0.0), sumS = vec4(0.0);
	float wD = 0.0, wS = 0.0;
	int R = int(P.B.x);
	for (int y = -R; y <= R; y++)
		for (int x = -R; x <= R; x++) {
			ivec2 q = px + ivec2(x, y) * P.A.y;
			if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ivec2(F.Size.xy)))) continue;
			float k = R == 2 ? K5[abs(x)] * K5[abs(y)] : K3[abs(x)] * K3[abs(y)];
			vec4 gq = imageLoad(uImg[g], q);
			if (gq.w <= 0.0) continue;
			vec3 nq = guideNormal(gq);
			float nn = max(dot(n, nq), 0.0);
			float dist = float(max(abs(x), abs(y)) * P.A.y);
			float wz = planes ? exp(-abs(dot(F.CamPos.xyz + pixelRay(vec2(q) + 0.5) * gq.z - pc, n)) / (guide.z * 0.0025 + 1e-3)) : exp(-abs(gq.z - guide.z) / (guide.z * (virt ? 0.03 : 0.004) * dist + 1e-3));
			if (virt && gq.w != guide.w) wz = 0.0;
			vec4 cq = imageLoad(uImg[IMG_DFIL0 + src], q), sq = imageLoad(uImg[IMG_SFIL0 + src], q);
			float rq = gq.y;
			float a = k * wz * pow(nn, 64.0) * exp(-abs(luma(cq.rgb) - ld) / phiD);
			float b = k * wz * pow(nn, specPow) * exp(-abs(luma(sq.rgb) - ls) / phiS) * exp(-abs(rq - rough) * 12.0);
			if (x != 0 || y != 0) b *= specReach * (dist <= 2.0 || rough > 0.2 ? 1.0 : 0.4);
			if (x == 0 && y == 0) { a = k; b = k; }
			sumD += vec4(cq.rgb * a, cq.a * a * a);
			wD += a;
			sumS += vec4(sq.rgb * b, sq.a * b * b);
			wS += b;
		}
	c = vec4(sumD.rgb / wD, sumD.a / (wD * wD));
	s = vec4(sumS.rgb / wS, sumS.a / (wS * wS));
	imageStore(uImg[IMG_DFIL0 + dst], px, c);
	imageStore(uImg[IMG_SFIL0 + dst], px, s);
	if (P.A.w != 0 && (F.Quality.z & FLAG_TEMPORAL) != 0) {
		imageStore(uImg[IMG_DHIST0 + P.A.x], px, vec4(c.rgb, lenD));
		if (specReach > 0.0) imageStore(uImg[IMG_SHIST0 + P.A.x], px, vec4(s.rgb, lenS));
	}
}
)GLSL";

	// Short filter of the direct light: the grain of the penumbras, not their edges. A.x parity
	inline const char* kDirect = R"GLSL(
void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	int img = IMG_SUNH0 + P.A.x, g = IMG_GUIDE0 + P.A.x;
	vec4 c = imageLoad(uImg[img], px), guide = imageLoad(uImg[g], px);
	if (guide.w <= 0.0) { imageStore(uImg[IMG_SUNF], px, c); return; }
	vec3 n = guideNormal(guide), pc = F.CamPos.xyz + pixelRay(vec2(px) + 0.5) * guide.z;
	bool planes = F.CamPos.w < 0.5 && guide.w > 0.6 && fract(guide.w) < 0.1;
	float m1 = 0.0, m2 = 0.0;
	for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) { float l = luma(imageLoad(uImg[img], clampPx(px + ivec2(x, y))).rgb); m1 += l; m2 += l * l; }
	float lc = luma(c.rgb), phi = sqrt(max(m2 / 9.0 - m1 * m1 / 81.0, 0.0)) * 1.2 + 0.01 * lc + 1e-4;
	vec4 sum = vec4(0.0);
	for (int y = -2; y <= 2; y++)
		for (int x = -2; x <= 2; x++) {
			ivec2 q = px + ivec2(x, y);
			if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ivec2(F.Size.xy)))) continue;
			vec4 gq = imageLoad(uImg[g], q);
			if (gq.w != guide.w) continue;
			vec3 v = imageLoad(uImg[img], q).rgb;
			float w = exp(-float(x * x + y * y) * 0.3) * pow(max(dot(n, guideNormal(gq)), 0.0), 64.0) * exp(-abs(luma(v) - lc) / phi);
			if (planes) w *= exp(-abs(dot(F.CamPos.xyz + pixelRay(vec2(q) + 0.5) * gq.z - pc, n)) / (guide.z * 0.0025 + 1e-3));
			sum += vec4(v, 1.0) * w;
		}
	imageStore(uImg[IMG_SUNF], px, sum.a > 0.0 ? vec4(sum.rgb / sum.a, c.a) : c);
}
)GLSL";

	// Everything together at the traced resolution (tone mapped: the next pass blends it). A.y filtered image (0/1, -1 = the noisy one)
	inline const char* kComposite = R"GLSL(
void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	vec4 e = imageLoad(uImg[IMG_EMIT], px);
	vec3 d, s;
	if (P.A.y >= 0) { d = imageLoad(uImg[IMG_DFIL0 + P.A.y], px).rgb; s = imageLoad(uImg[IMG_SFIL0 + P.A.y], px).rgb; }
	else { d = imageLoad(uImg[IMG_DIFF], px).rgb; s = imageLoad(uImg[IMG_SPEC], px).rgb; }
	if ((F.Quality.z & FLAG_DIRECT) != 0) d += imageLoad(uImg[P.A.y >= 0 ? IMG_SUNF : IMG_SUN], px).rgb;
	vec3 c = e.rgb + d * imageLoad(uImg[IMG_DALB], px).rgb + s * imageLoad(uImg[IMG_SALB], px).rgb;
	imageStore(uImg[IMG_COMP], px, vec4(c / (1.0 + max3(c)), e.a));
}
)GLSL";

	// Final image at the output resolution: temporal anti-aliasing (and upsampling: the jittered samples of
	// several frames fill the pixels). A.x parity, A.y filtered image, A.z history valid,
	// B.x weight of the accumulated image, B.y 1 = debug view
	inline const char* kResolve = R"GLSL(
vec3 untonemap(vec3 c) { return c / max(1.0 - max3(c), 1e-3); }
vec3 heat(float x) { x = clamp(x, 0.0, 1.0); return clamp(vec3(x * 3.0 - 1.5, 1.5 - abs(x * 3.0 - 1.5), 1.5 - x * 3.0), 0.0, 1.0); }
vec3 bufferView(ivec2 px, int cur) {
	vec4 guide = imageLoad(uImg[IMG_GUIDE0 + cur], px), motion = imageLoad(uImg[IMG_MOTION], px);
	vec4 dh = imageLoad(uImg[IMG_DHIST0 + cur], px);
	switch (F.Quality.w) {
		case 9: return vec3(0.5 + motion.xy * F.Size.xy * 0.05, 0.5);
		case 10: return vec3(1.0 - exp(-guide.z * 0.05));
		case 11: return guide.w > 0.0 ? guideNormal(guide) * 0.5 + 0.5 : vec3(0.0);
		case 12: return heat(dh.a / 32.0);
		case 13: return vec3(sqrt(imageLoad(uImg[IMG_DFIL0 + max(P.A.y, 0)], px).a), sqrt(imageLoad(uImg[IMG_SFIL0 + max(P.A.y, 0)], px).a), 0.0);
		case 14: return guide.w > 0.0 && dh.a <= 1.0 ? vec3(1.0, 0.1, 0.1) : vec3(0.05);
		case 15: return imageLoad(uImg[IMG_EMIT], px).rgb + (imageLoad(uImg[IMG_DIFF], px).rgb + imageLoad(uImg[IMG_SUN], px).rgb) * imageLoad(uImg[IMG_DALB], px).rgb + imageLoad(uImg[IMG_SPEC], px).rgb * imageLoad(uImg[IMG_SALB], px).rgb;
		case 16: return imageLoad(uImg[IMG_DFIL0 + max(P.A.y, 0)], px).rgb;
		case 17: return imageLoad(uImg[IMG_SFIL0 + max(P.A.y, 0)], px).rgb;
	}
	return vec3(0.0);
}
void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Out.xy)))) return;
	int cur = P.A.x, prev = 1 - cur;
	vec2 at = (vec2(px) + 0.5) * F.Out.zw * F.Size.xy;   // in traced pixels
	ivec2 c0 = clampPx(ivec2(floor(at)));
	if (F.Quality.w >= 9) { imageStore(uImg[IMG_OUT], px, vec4(bufferView(c0, cur), 0.0)); return; }
	if (P.B.y > 0.5) { imageStore(uImg[IMG_OUT], px, vec4(untonemap(imageLoad(uImg[IMG_COMP], c0).rgb), 0.0)); return; }
	float wa = P.B.x;
	vec4 result = vec4(0.0);
	{
		vec3 m1 = vec3(0.0), m2 = vec3(0.0);
		vec4 sum = vec4(0.0);
		float total = 0.0, best = 0.0, nearest = 1e9;
		vec2 motion = vec2(0.0);
		// Upsampling: narrower than the traced pixels
		float sharp = 2.3 * max(F.Out.x * F.Size.z, 1.0);
		bool jittered = F.Accum.z == 0;
		for (int y = -1; y <= 1; y++)
			for (int x = -1; x <= 1; x++) {
				ivec2 q = clampPx(c0 + ivec2(x, y));
				vec4 c = imageLoad(uImg[IMG_COMP], q);
				m1 += c.rgb; m2 += c.rgb * c.rgb;
				vec2 off = vec2(c0 + ivec2(x, y)) + 0.5 + (jittered ? F.Jitter.xy : vec2(0.0)) - at;
				float w = exp(-dot(off, off) * sharp);
				sum += c * w;
				total += w;
				best = max(best, w);
				float z = imageLoad(uImg[IMG_GUIDE0 + cur], q).z;
				if (z < nearest) { nearest = z; motion = imageLoad(uImg[IMG_MOTION], q).xy; }
			}
		vec4 t = sum / max(total, 1e-5);
		m1 /= 9.0;
		vec3 sd = sqrt(max(m2 / 9.0 - m1 * m1, vec3(0.0)));
		vec2 uv = (vec2(px) + 0.5) * F.Out.zw + motion;
		if (P.A.z != 0 && (F.Quality.z & FLAG_TAA) != 0 && all(greaterThan(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0)))) {
			vec4 h = textureLod(uTexImg[IMG_TAA0 + prev], uv, 0.0);
			vec3 ht = clamp(h.rgb, m1 - sd * 1.25, m1 + sd * 1.25);
			float speed = length(motion * F.Out.xy);
			float a = mix(0.08, 0.2, clamp(speed * 0.1, 0.0, 1.0));
			// A pixel without a sample near its center this frame trusts its history
			a *= clamp(best * 1.6, 0.25, 1.0);
			t.rgb = mix(ht, t.rgb, a);
			t.a = mix(h.a, t.a, 0.1);
		}
		imageStore(uImg[IMG_TAA0 + cur], px, t);
		result = vec4(untonemap(t.rgb), t.a);
	}
	if (wa > 0.0) {
		vec4 a = F.Out.x > F.Size.x + 0.5 ? textureLod(uTexImg[IMG_ACCUM], (vec2(px) + 0.5) * F.Out.zw * F.Size.xy / vec2(imageSize(uImg[IMG_ACCUM])), 0.0) : imageLoad(uImg[IMG_ACCUM], px);
		result = wa >= 1.0 ? a : mix(result, a, wa);
	}
	// Alpha: part of the pixel that is emitted light (bloom source)
	imageStore(uImg[IMG_OUT], px, vec4(result.rgb, clamp(result.a / max(max3(result.rgb), 1e-4), 0.0, 1.0)));
}
)GLSL";

	// ============================================================================
	// FILTER, SECOND VERSION
	// The same mathematics with far fewer reads: neighbourhoods are read once per group of 8 x 8 pixels,
	// bilinear fetches use the sampler when the four texels are valid, what the filter needs of the guide
	// takes 8 bytes instead of 16, and the evidence of changes is summed once per 2 x 2 pixels
	// ============================================================================

	inline const char* kFilterCommon = R"GLSL(
// Normal (11 + 11 bits) and roughness (7) as a float that is never a NaN or a denormal (bit 30 is 0, bit 29 is 1) | distance (0 = sky, negative = behind glass, in a mirror)
// (the lowest 8 bits of the distance are the hash of the surface)
vec2 packFilterGuide(vec4 guide, float hash) {
	if (guide.w <= 0.0) return vec2(uintBitsToFloat(1u << 29), 0.0);
	vec2 o = clamp(octEncode(guideNormal(guide)) * 0.5 + 0.5, 0.0, 1.0);
	uint bits = uint(o.x * 2047.0 + 0.5) | (uint(o.y * 2047.0 + 0.5) << 11) | ((guide.w < 0.6 ? 127u : uint(clamp(guide.y, 0.0, 1.0) * 126.0 + 0.5)) << 22) | (1u << 29);
	float z = uintBitsToFloat((floatBitsToUint(max(guide.z, 1e-6)) & 0xFFFFFF00u) | uint(hash - 1.0));
	return vec2(uintBitsToFloat(bits), fract(guide.w) > 0.1 && guide.w > 0.6 ? -z : z);
}
float filterHash(float z) { return z == 0.0 ? 0.0 : float(floatBitsToUint(z) & 255u) + 1.0; }
vec3 filterNormal(float g) { uint b = floatBitsToUint(g); return octDecode(vec2(float(b & 2047u), float((b >> 11) & 2047u)) / 2047.0 * 2.0 - 1.0); }
float filterRough(float g) { return min(float((floatBitsToUint(g) >> 22) & 127u) / 126.0, 1.0); }
bool filterVolume(float g) { return ((floatBitsToUint(g) >> 22) & 127u) == 127u; }
float comp(vec3 c) { float l = luma(c); return l / (1.0 + l); }
// Lengths of the histories (whole numbers up to 127) with the surface they belong to (4 + 4 bits)
vec2 packBook(float lenD, float lenS, float hash) { uint h = uint(max(hash - 1.0, 0.0)); return clamp(floor(vec2(lenD, lenS) + 0.5), vec2(1.0), vec2(127.0)) + 128.0 * vec2(float(h & 15u), float(h >> 4)); }
float bookHash(vec2 b) { return b.x <= 0.0 ? 0.0 : floor(b.x / 128.0) + 16.0 * floor(b.y / 128.0) + 1.0; }
vec2 bookLengths(vec2 b) { return mod(b, 128.0); }
)GLSL";

	// Evidence that the light changed, every 2 x 2 pixels, and over the tile of 16 x 16 that the group is (the middle of it speaks)
	inline const char* kDetect2 = R"GLSL(
shared vec4 gD[64], gS[64];
shared float gI[64];
void main() {
	ivec2 id = ivec2(gl_GlobalInvocationID.xy), base = id * 2;
	uint li = gl_LocalInvocationIndex;
	int prev = 1 - P.A.x;
	vec4 D = vec4(0.0), S = vec4(0.0);
	float mine = 0.0;
	if (all(lessThan(base + 1, ivec2(F.Size.xy)))) {
		mine = imageLoad(uImg[IMG_MOTION], base).w;
		if (mine > 0.0) for (int i = 0; i < 4; i++) {
			ivec2 q = base + ivec2(i & 1, i >> 1);
			vec4 m = imageLoad(uImg[IMG_MOTION], q);
			if (m.w != mine) continue;
			ivec2 o = ivec2(floor((vec2(q) + 0.5) * F.Size.zw * F.Size.xy + m.xy * F.Size.xy));
			if (any(lessThan(o, ivec2(0))) || any(greaterThanEqual(o, ivec2(F.Size.xy)))) continue;
			vec4 book = imageLoad(uImg[IMG_BOOK0 + prev], o);
			if (bookHash(book.xy) != mine) continue;
			vec4 st = imageLoad(uImg[IMG_STAT0 + prev], o);
			D += vec4(comp(imageLoad(uImg[IMG_DIFF], q).rgb) - st.x, book.z - st.x, max(st.y - st.x * st.x, 0.0), 1.0);
			S += vec4(comp(imageLoad(uImg[IMG_SPEC], q).rgb) - st.z, book.w - st.z, max(st.w - st.z * st.z, 0.0), 1.0);
		}
		imageStore(uImg[IMG_CHANGED], id, D);
		imageStore(uImg[IMG_CHANGES], id, S);
	}
	gD[li] = D; gS[li] = S; gI[li] = mine;
	barrier();
	if (li != 0u) return;
	ivec2 hs = ivec2(F.Size.xy) >> 1;
	vec2 mid = vec2(min(id * 2 + 8, ivec2(F.Size.xy) - 1)) * 0.5 - vec2(id);
	float identity = gI[int(mid.y) * 8 + int(mid.x)];
	D = S = vec4(0.0);
	if (identity > 0.0) for (int i = 0; i < 64; i++) if (gI[i] == identity) { D += gD[i]; S += gS[i]; }
	imageStore(uImg[IMG_CHANGED], id / 8 + ivec2(0, hs.y), D);
	imageStore(uImg[IMG_CHANGES], id / 8 + ivec2(0, hs.y), S);
}
)GLSL";

	// The evidence of every 2 x 2 pixels and its neighbours, judged once. Out: how much the slow and the fast
	// history are no longer valid, diffuse and specular
	inline const char* kDetectSum = R"GLSL(
shared float gI[100], gTI[9];
shared vec4 gD[100], gS[100], gTD[9], gTS[9];
vec2 changeTest(vec4 sum, float least, float lenSlow, vec2 visible) {
	float n = sum.w;
	if (n < least) return vec2(0.0);
	float dNow = abs(sum.x) / n, dFast = abs(sum.y) / n, dLate = abs(sum.x - sum.y) / n, var = sum.z / n + 1e-5;
	float one = sqrt(var / n);
	float zNow = dNow / (one * sqrt(1.0 + 1.0 / lenSlow));
	float zFast = lenSlow > 8.0 ? dFast / (one * sqrt(1.0 / 9.0 + 1.0 / lenSlow)) : 0.0;
	float zLate = dLate / (one * sqrt(1.0 + 1.0 / 9.0));
	vec2 z = smoothstep(vec2(F.Filter.x), vec2(F.Filter.x + F.Filter.y), vec2(max(zNow, zFast), zLate));
	return z * smoothstep(vec2(visible.x), vec2(visible.y), vec2(max(dNow, dFast), dLate));
}
void main() {
	ivec2 hs = ivec2(F.Size.xy) >> 1, origin = ivec2(gl_WorkGroupID.xy) * 8 - 1;
	for (uint i = gl_LocalInvocationIndex; i < 100u; i += 64u) {
		ivec2 q = origin + ivec2(i % 10u, i / 10u);
		bool in_ = all(greaterThanEqual(q, ivec2(0))) && all(lessThan(q, hs));
		gI[i] = in_ ? imageLoad(uImg[IMG_MOTION], q * 2).w : 0.0;
		gD[i] = in_ ? imageLoad(uImg[IMG_CHANGED], q) : vec4(0.0);
		gS[i] = in_ ? imageLoad(uImg[IMG_CHANGES], q) : vec4(0.0);
	}
	// The tiles of 16 x 16 pixels around: the group is one of them
	ivec2 tile = ivec2(gl_WorkGroupID.xy), ts = (hs + 7) / 8;
	if (gl_LocalInvocationIndex < 9u) {
		ivec2 q = tile + ivec2(gl_LocalInvocationIndex % 3u, gl_LocalInvocationIndex / 3u) - 1;
		bool in_ = all(greaterThanEqual(q, ivec2(0))) && all(lessThan(q, ts));
		gTI[gl_LocalInvocationIndex] = in_ ? imageLoad(uImg[IMG_MOTION], min(q * 16 + 8, ivec2(F.Size.xy) - 1)).w : 0.0;
		gTD[gl_LocalInvocationIndex] = in_ ? imageLoad(uImg[IMG_CHANGED], q + ivec2(0, hs.y)) : vec4(0.0);
		gTS[gl_LocalInvocationIndex] = in_ ? imageLoad(uImg[IMG_CHANGES], q + ivec2(0, hs.y)) : vec4(0.0);
	}
	barrier();
	ivec2 id = ivec2(gl_GlobalInvocationID.xy), base = id * 2;
	if (any(greaterThanEqual(id, hs))) return;
	int c = (int(gl_LocalInvocationID.y) + 1) * 10 + int(gl_LocalInvocationID.x) + 1;
	float identity = gI[c];
	if (identity <= 0.0) { imageStore(uImg[IMG_CHANGE], id, vec4(0.0)); return; }
	vec4 D = vec4(0.0), S = vec4(0.0);
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++) {
			int k = c + y * 10 + x;
			if (gI[k] != identity) continue;
			D += gD[k]; S += gS[k];
		}
	vec2 uv = (vec2(base) + 0.5) * F.Size.zw + imageLoad(uImg[IMG_MOTION], base).xy;
	ivec2 o = clampPx(ivec2(floor(uv * F.Size.xy)));
	vec2 lens = max(bookLengths(imageLoad(uImg[IMG_BOOK0 + 1 - P.A.x], o).xy), vec2(1.0));
	float lenD = lens.x, lenS = lens.y;
	vec2 cD = changeTest(D, 6.0, lenD, vec2(0.008, 0.03)), cS = changeTest(S, 6.0, lenS, vec2(0.008, 0.03));
	vec2 tp = (vec2(base) + 1.0) / 16.0 - 0.5;
	ivec2 tb = ivec2(floor(tp));
	vec2 f = tp - vec2(tb);
	D = S = vec4(0.0);
	for (int i = 0; i < 4; i++) {
		ivec2 q = tb + ivec2(i & 1, i >> 1) - tile + 1;
		int k = q.y * 3 + q.x;
		if (any(lessThan(q, ivec2(0))) || any(greaterThan(q, ivec2(2))) || gTI[k] != identity) continue;
		float w = ((i & 1) == 0 ? 1.0 - f.x : f.x) * ((i >> 1) == 0 ? 1.0 - f.y : f.y);
		D += gTD[k] * w;
		S += gTS[k] * w;
	}
	cD = max(cD, changeTest(D, 48.0, lenD, vec2(0.004, 0.012)));
	cS = max(cS, changeTest(S, 48.0, lenS, vec2(0.004, 0.012)));
	imageStore(uImg[IMG_CHANGE], id, vec4(cD, cS));
}
)GLSL";

	inline const char* kTemporal2 = R"GLSL(
const int B = 2, T = 12;
shared float gI[T * T];
shared vec3 gSun[T * T], gSpec[T * T];
shared vec2 gLum[T * T];
// History of the same surface (see the first version). all4: the sampler may be used
bool taps(vec2 uv, vec4 guide, float hash, vec3 expected, int gPrev, out vec4 w, out ivec2 base, out bool all4) {
	vec2 p = uv * F.Size.xy - 0.5;
	base = ivec2(floor(p));
	vec2 f = p - vec2(base);
	w = vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);
	all4 = true;
	vec3 n = guideNormal(guide);
	float dist = distance(expected, F.PrevCamPos.xyz);
	float tolerance = max(0.004 * dist, 0.004);
	for (int i = 0; i < 4; i++) {
		ivec2 q = base + ivec2(i & 1, i >> 1);
		if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ivec2(F.Size.xy)))) { w[i] = 0.0; all4 = false; continue; }
		if ((F.Quality.z & FLAG_REJECT) == 0) continue;
		vec2 g = imageLoad(uImg[gPrev], q).xy;
		float gz = abs(g.y);
		vec3 nq = filterNormal(g.x);
		bool ok;
		if ((F.Quality.z & FLAG_IDS) != 0) {
			if (filterHash(g.y) != hash || (g.y < 0.0) != (fract(guide.w) > 0.1 && guide.w > 0.6)) ok = false;
			else if (guide.w < 0.6) ok = true;
			else if (g.y < 0.0) ok = abs(gz - dist) < 0.1 * dist + 0.02 && dot(nq, n) > 0.5;
			else {
				vec3 pq = F.CamPos.w > 0.5 ? expected : F.PrevCamPos.xyz + prevPixelRay(vec2(q) + 0.5) * gz;
				ok = abs(dot(pq - expected, nq)) < tolerance * 2.0 && dot(nq, n) > 0.5;
			}
		}
		else ok = abs(gz - dist) <= 0.05 * dist + 0.02 && dot(nq, n) >= 0.7 && g.y != 0.0;
		if (!ok) { w[i] = 0.0; all4 = false; }
	}
	float sum = w.x + w.y + w.z + w.w;
	if (sum < 0.01) return false;
	w /= sum;
	return true;
}
vec4 fetch(int img, vec2 uv, ivec2 base, vec4 w, bool all4) {
	if (all4) return textureLod(uTexImg[img], uv * F.Size.xy / vec2(imageSize(uImg[img])), 0.0);
	return imageLoad(uImg[img], clampPx(base)) * w.x + imageLoad(uImg[img], clampPx(base + ivec2(1, 0))) * w.y +
		imageLoad(uImg[img], clampPx(base + ivec2(0, 1))) * w.z + imageLoad(uImg[img], clampPx(base + ivec2(1, 1))) * w.w;
}
vec3 squash(vec3 c) { return c / (1.0 + max3(c)); }
vec3 unsquash(vec3 c) { return c / max(1.0 - max3(c), 1e-3); }

void main() {
	bool direct = (F.Quality.z & FLAG_DIRECT) != 0;
	int cur = P.A.x, prev = 1 - cur;
	ivec2 origin = ivec2(gl_WorkGroupID.xy) * 8 - B;
	for (uint i = gl_LocalInvocationIndex; i < uint(T * T); i += 64u) {
		ivec2 q = clampPx(origin + ivec2(i % uint(T), i / uint(T)));
		vec3 dq = imageLoad(uImg[IMG_DIFF], q).rgb, sq = imageLoad(uImg[IMG_SPEC], q).rgb;
		if (direct) gI[i] = imageLoad(uImg[IMG_MOTION], q).w;
		gLum[i] = vec2(luma(dq), luma(sq));
		gSpec[i] = squash(sq);
		if (direct) gSun[i] = squash(imageLoad(uImg[IMG_SUN], q).rgb);
	}
	barrier();
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	int center = (int(gl_LocalInvocationID.y) + B) * T + int(gl_LocalInvocationID.x) + B;
	vec4 d = imageLoad(uImg[IMG_DIFF], px), s = imageLoad(uImg[IMG_SPEC], px);
	vec4 guide = imageLoad(uImg[IMG_GUIDE0 + cur], px);
	vec4 motion = imageLoad(uImg[IMG_MOTION], px);
	vec2 fgNow = packFilterGuide(guide, motion.w);
	imageStore(uImg[IMG_FG0 + cur], px, vec4(fgNow, 0.0, 0.0));
	if (guide.w <= 0.0) {
		// Sky: nothing to filter
		imageStore(uImg[IMG_DFIL0], px, vec4(d.rgb, 0.0));
		imageStore(uImg[IMG_SFIL0], px, vec4(s.rgb, 0.0));
		imageStore(uImg[IMG_BOOK0 + cur], px, vec4(0.0));
		if (direct) imageStore(uImg[IMG_SUNH0 + cur], px, vec4(imageLoad(uImg[IMG_SUN], px).rgb, 1.0));
		return;
	}
	float rough = guide.y;
	vec4 dh = vec4(d.rgb, 1.0), sh = vec4(s.rgb, 1.0);
	vec2 ld = vec2(luma(d.rgb), luma(d.rgb) * luma(d.rgb)), ls = vec2(luma(s.rgb), luma(s.rgb) * luma(s.rgb));
	vec4 mom = vec4(ld, ls);
	float cd = comp(d.rgb), cs = comp(s.rgb);
	vec4 stat = vec4(cd, cd * cd, cs, cs * cs);
	vec4 fastD = vec4(d.rgb, cd), fastS = vec4(s.rgb, cs);
	vec4 sun = direct ? vec4(imageLoad(uImg[IMG_SUN], px).rgb, 1.0) : vec4(0.0);
	if (P.A.y != 0 && (F.Quality.z & FLAG_TEMPORAL) != 0) {
		bool follow = (F.Quality.z & FLAG_REPROJECT) != 0, virt = fract(guide.w) > 0.1;
		if (!follow) motion.xy = vec2(0.0);
		vec2 uv = (vec2(px) + 0.5) * F.Size.zw + motion.xy;
		vec3 here = F.CamPos.xyz + pixelRay(vec2(px) + 0.5) * guide.z;
		vec3 was = F.PrevCamPos.xyz + prevPixelRay(uv * F.Size.xy) * motion.z;
		vec4 w; ivec2 base; bool all4;
		if (taps(uv, guide, motion.w, was, IMG_FG0 + prev, w, base, all4)) {
			vec4 hd = fetch(IMG_DHIST0 + prev, uv, base, w, all4);
			vec4 hm = fetch(IMG_MOM0 + prev, uv, base, w, all4);
			vec4 hst = fetch(IMG_STAT0 + prev, uv, base, w, all4);
			vec4 hf = fetch(IMG_FASTD0 + prev, uv, base, w, all4);
			vec4 sm = hm, sst = hst;
			float len = min(hd.a + 1.0, float(P.A.z));
			if (virt) {
				vec3 m1 = vec3(0.0), m2 = vec3(0.0);
				for (int y = -2; y <= 2; y++)
					for (int x = -2; x <= 2; x++) { vec3 c = squash(imageLoad(uImg[IMG_DIFF], clampPx(px + ivec2(x, y))).rgb); m1 += c; m2 += c * c; }
				m1 /= 25.0;
				vec3 sd = sqrt(max(m2 / 25.0 - m1 * m1, vec3(0.0))) * 0.6;
				hd.rgb = unsquash(clamp(squash(hd.rgb), m1 - sd, m1 + sd));
			}
			// Evidence of the 2 x 2 pixels this one is in (or of the next ones, when they belong to another object)
			vec4 change = vec4(0.0);
			if ((F.Quality.z & FLAG_ANTILAG) != 0) {
				ivec2 q = px >> 1, hs = (ivec2(F.Size.xy) >> 1) - 1;
				q = min(q, hs);
				bool mine = imageLoad(uImg[IMG_MOTION], q * 2).w == motion.w;
				for (int i = 0; i < 4 && !mine; i++) {
					ivec2 n = clamp((px >> 1) + (i == 0 ? ivec2(1, 0) : i == 1 ? ivec2(-1, 0) : i == 2 ? ivec2(0, 1) : ivec2(0, -1)), ivec2(0), hs);
					if (imageLoad(uImg[IMG_MOTION], n * 2).w == motion.w) { q = n; mine = true; }
				}
				if (mine) change = imageLoad(uImg[IMG_CHANGE], q);
				hd.rgb = mix(hd.rgb, hf.rgb, change.x);
				len = mix(mix(len, min(len, 3.0), change.x), min(len, 2.0), change.y);
				hst.xy = mix(hst.xy, vec2(hf.a, hf.a * hf.a + max(hst.y - hst.x * hst.x, 0.0)), change.x);
				hm.xy = mix(hm.xy, vec2(luma(hf.rgb), luma(hf.rgb) * luma(hf.rgb) + max(hm.y - hm.x * hm.x, 0.0)), change.x);
			}
			if (direct) {
				// Shadows: what is not around now is a ghost
				vec4 h = fetch(IMG_SUNH0 + prev, uv, base, w, all4);
				vec3 m1 = vec3(0.0), m2 = vec3(0.0);
				float n = 0.0;
				for (int y = -2; y <= 2; y++)
					for (int x = -2; x <= 2; x++) {
						int k = center + y * T + x;
						if (gI[k] != motion.w) continue;
						vec3 c = gSun[k];
						m1 += c; m2 += c * c; n += 1.0;
					}
				m1 /= n;
				vec3 sd = sqrt(max(m2 / n - m1 * m1, vec3(0.0)));
				vec3 k = unsquash(clamp(squash(h.rgb), m1 - sd, m1 + sd));
				sun.a = min(h.a + 1.0, 12.0);
				sun.rgb = mix(k, sun.rgb, 1.0 / sun.a);
			}
			float a = 1.0 / len;
			dh = vec4(mix(hd.rgb, d.rgb, a), len);
			mom.xy = mix(hm.xy, ld, max(a, 0.1));
			stat.xy = mix(hst.xy, stat.xy, a);
			fastD = mix(hf, fastD, max(a, mix(0.2, 0.5, change.y)));
			// Reflections move with what they reflect, not with the surface
			vec4 ws = w; ivec2 bs = base;
			vec2 suv = uv;
			bool ok = true, alls = all4, own = false;
			float cap = float(P.A.w);
			if (rough < 0.4 && follow && F.CamPos.w < 0.5 && !virt) {
				vec3 virt_ = F.CamPos.xyz + pixelRay(vec2(px) + 0.5) * (guide.z + min(s.a, 50.0) * (1.0 - rough / 0.4));
				virt_ += was - here;
				vec4 pc = F.PrevViewProj * vec4(virt_, 1.0);
				if (pc.w > 0.0) {
					suv = pc.xy / pc.w * 0.5 + 0.5;
					own = true;
					vec3 at = F.PrevCamPos.xyz + prevPixelRay(suv * F.Size.xy) * motion.z;
					float gv = imageLoad(uImg[IMG_FG0 + prev], clampPx(ivec2(suv * F.Size.xy))).y;
					if (filterHash(gv) == motion.w) at = F.PrevCamPos.xyz + prevPixelRay(suv * F.Size.xy) * abs(gv);
					ok = taps(suv, guide, motion.w, at, IMG_FG0 + prev, ws, bs, alls);
				}
				cap = min(cap, mix(10.0, cap, rough / 0.4));
			}
			if (ok) {
				vec4 hs = fetch(IMG_SHIST0 + prev, suv, bs, ws, alls);
				vec4 hfs = fetch(IMG_FASTS0 + prev, suv, bs, ws, alls);
				if (own) {
					sst = fetch(IMG_STAT0 + prev, suv, bs, ws, alls);
					sm = fetch(IMG_MOM0 + prev, suv, bs, ws, alls);
				}
				if (rough < 0.35) {
					vec3 m1 = vec3(0.0), m2 = vec3(0.0);
					for (int y = -2; y <= 2; y++)
						for (int x = -2; x <= 2; x++) { vec3 c = gSpec[center + y * T + x]; m1 += c; m2 += c * c; }
					m1 /= 25.0;
					vec3 sd = sqrt(max(m2 / 25.0 - m1 * m1, vec3(0.0))) * mix(1.0, 2.5, rough / 0.35);
					hs.rgb = unsquash(clamp(squash(hs.rgb), m1 - sd, m1 + sd));
				}
				float lenS = min(hs.a + 1.0, cap), lateS = 0.0;
				if ((F.Quality.z & FLAG_ANTILAG) != 0) {
					vec2 changeS = rough < 0.15 ? change.xy * 0.5 : max(change.xy * 0.5, change.zw);
					hs.rgb = mix(hs.rgb, hfs.rgb, changeS.x);
					lenS = mix(mix(lenS, min(lenS, 3.0), changeS.x), min(lenS, 2.0), changeS.y);
					lateS = changeS.y;
					sst.zw = mix(sst.zw, vec2(hfs.a, hfs.a * hfs.a + max(sst.w - sst.z * sst.z, 0.0)), changeS.x);
				}
				float as = 1.0 / lenS;
				sh = vec4(mix(hs.rgb, s.rgb, as), lenS);
				mom.zw = mix(sm.zw, ls, max(as, 0.1));
				stat.zw = mix(sst.zw, stat.zw, as);
				fastS = mix(hfs, fastS, max(as, mix(0.2, 0.5, lateS)));
			}
		}
	}
	if (direct) imageStore(uImg[IMG_SUNH0 + cur], px, sun);
	imageStore(uImg[IMG_STAT0 + cur], px, stat);
	imageStore(uImg[IMG_FASTD0 + cur], px, fastD);
	imageStore(uImg[IMG_FASTS0 + cur], px, fastS);
	vec2 var = max(vec2(mom.y - mom.x * mom.x, mom.w - mom.z * mom.z), vec2(0.0));
	if (min(dh.a, sh.a) < 4.0) {
		vec4 m = vec4(0.0);
		for (int y = -2; y <= 2; y++)
			for (int x = -2; x <= 2; x++) { vec2 l = gLum[center + y * T + x]; m += vec4(l.x, l.x * l.x, l.y, l.y * l.y); }
		m /= 25.0;
		vec2 sv = max(vec2(m.y - m.x * m.x, m.w - m.z * m.z), vec2(0.0));
		if (dh.a < 4.0) var.x = max(var.x, sv.x) * 4.0 / dh.a;
		if (sh.a < 4.0) var.y = max(var.y, sv.y) * 4.0 / sh.a;
	}
	if (dh.a >= 4.0) var.x *= pow(dh.a * 0.25, -F.Filter.w);
	if (sh.a >= 4.0) var.y *= pow(sh.a * 0.25, -F.Filter.w);
	imageStore(uImg[IMG_MOM0 + cur], px, mom);
	imageStore(uImg[IMG_BOOK0 + cur], px, vec4(packBook(dh.a, sh.a, motion.w), fastD.a, fastS.a));
	imageStore(uImg[IMG_DFIL0], px, vec4(dh.rgb, var.x));
	imageStore(uImg[IMG_SFIL0], px, vec4(sh.rgb, var.y));
}
)GLSL";

	// Wavelet pass. BORDER > 0: the step, its neighbours come from the memory of the group; 0: any step, read one by one
	inline const char* kAtrous2 = R"GLSL(
#if BORDER > 0
const int T = 8 + 2 * BORDER;
shared vec2 gG[T * T];
shared vec4 gD[T * T], gS[T * T];
#endif
void main() {
	int src = P.A.z, dst = 1 - src;
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
#if BORDER > 0
	ivec2 origin = ivec2(gl_WorkGroupID.xy) * 8 - BORDER;
	for (uint i = gl_LocalInvocationIndex; i < uint(T * T); i += 64u) {
		ivec2 q = origin + ivec2(i % uint(T), i / uint(T));
		bool in_ = all(greaterThanEqual(q, ivec2(0))) && all(lessThan(q, ivec2(F.Size.xy)));
		gG[i] = in_ ? imageLoad(uImg[IMG_FG0 + P.A.x], q).xy : vec2(0.0);
		gD[i] = in_ ? imageLoad(uImg[IMG_DFIL0 + src], q) : vec4(0.0);
		gS[i] = in_ ? imageLoad(uImg[IMG_SFIL0 + src], q) : vec4(0.0);
	}
	barrier();
	int at = (int(gl_LocalInvocationID.y) + BORDER) * T + int(gl_LocalInvocationID.x) + BORDER;
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	vec4 c = gD[at], s = gS[at];
	vec2 fg = gG[at];
#else
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	vec4 c = imageLoad(uImg[IMG_DFIL0 + src], px), s = imageLoad(uImg[IMG_SFIL0 + src], px);
	vec2 fg = imageLoad(uImg[IMG_FG0 + P.A.x], px).xy;
#endif
	if (fg.y == 0.0) { imageStore(uImg[IMG_DFIL0 + dst], px, c); imageStore(uImg[IMG_SFIL0 + dst], px, s); return; }
	bool virt = fg.y < 0.0;
	float identity = filterHash(fg.y);
	vec3 n = filterNormal(fg.x);
	float rough = filterRough(fg.x), z = abs(fg.y);
	float ld = luma(c.rgb), ls = luma(s.rgb);
	float vd = 0.0, vs = 0.0;
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++) {
			float w = (x == 0 ? 0.5 : 0.25) * (y == 0 ? 0.5 : 0.25);
#if BORDER > 0
			int k = at + y * T + x;
			vd += gD[k].a * w;
			vs += gS[k].a * w;
#else
			ivec2 q = clampPx(px + ivec2(x, y) * P.A.y);
			vd += imageLoad(uImg[IMG_DFIL0 + src], q).a * w;
			vs += imageLoad(uImg[IMG_SFIL0 + src], q).a * w;
#endif
		}
	float phiD = 4.0 * sqrt(max(vd, 0.0)) + 1e-3, phiS = 4.0 * sqrt(max(vs, 0.0)) + 1e-3;
	if ((F.Quality.z & FLAG_VARIANCE) == 0) { phiD = 0.5 * ld + 1e-3; phiS = 0.5 * ls + 1e-3; }
	float specPow = mix(2048.0, 64.0, clamp(rough * 2.0, 0.0, 1.0));
	bool planes = (F.Quality.z & FLAG_IDS) != 0 && F.CamPos.w < 0.5 && !filterVolume(fg.x) && !virt;
	float specReach = rough < 0.045 ? 0.0 : clamp(rough * 3.0, 0.15, 1.0);
	vec3 ray0 = F.Ray0.xyz + F.RayDX.xyz * (float(px.x) + 0.5) + F.RayDY.xyz * (float(px.y) + 0.5);
	float plane = dot(ray0, n) * inversesqrt(dot(ray0, ray0)) * z, zScale = 1.0 / (z * 0.0025 + 1e-3);
	float iD = 1.0 / phiD, iS = 1.0 / phiS;
	const float E = 1.442695;
	vec4 sumD = vec4(c.rgb, c.a * 0.25) * 0.25, sumS = vec4(s.rgb, s.a * 0.25) * 0.25;
	float wD = 0.25, wS = 0.25;
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++) {
			if (x == 0 && y == 0) continue;
			ivec2 off = ivec2(x, y) * P.A.y;
#if BORDER > 0
			int kq = at + off.y * T + off.x;
			vec2 gq = gG[kq];
			if (gq.y == 0.0) continue;
			vec4 cq = gD[kq], sq = gS[kq];
#else
			ivec2 q = px + off;
			if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ivec2(F.Size.xy)))) continue;
			vec2 gq = imageLoad(uImg[IMG_FG0 + P.A.x], q).xy;
			if (gq.y == 0.0) continue;
			vec4 cq = imageLoad(uImg[IMG_DFIL0 + src], q), sq = imageLoad(uImg[IMG_SFIL0 + src], q);
#endif
			if (virt && filterHash(gq.y) != identity) continue;
			float k = (x == 0 ? 0.5 : 0.25) * (y == 0 ? 0.5 : 0.25);
			float zq = abs(gq.y), dist = float(P.A.y), e;
			if (planes) {
				vec3 rq = ray0 + F.RayDX.xyz * float(off.x) + F.RayDY.xyz * float(off.y);
				e = abs(dot(rq, n) * inversesqrt(dot(rq, rq)) * zq - plane) * zScale;
			}
			else e = abs(zq - z) / (z * (virt ? 0.03 : 0.004) * dist + 1e-3);
			float nn = log2(max(dot(n, filterNormal(gq.x)), 1e-4));
			float a = k * exp2(64.0 * nn - E * (e + abs(luma(cq.rgb) - ld) * iD));
			float b = k * exp2(specPow * nn - E * (e + abs(luma(sq.rgb) - ls) * iS + abs(filterRough(gq.x) - rough) * 12.0));
			b *= specReach * (dist <= 2.0 || rough > 0.2 ? 1.0 : 0.4);
			sumD += vec4(cq.rgb * a, cq.a * a * a);
			wD += a;
			sumS += vec4(sq.rgb * b, sq.a * b * b);
			wS += b;
		}
	c = vec4(sumD.rgb / wD, sumD.a / (wD * wD));
	s = vec4(sumS.rgb / wS, sumS.a / (wS * wS));
	imageStore(uImg[IMG_DFIL0 + dst], px, c);
	imageStore(uImg[IMG_SFIL0 + dst], px, s);
	if (P.A.w != 0 && (F.Quality.z & FLAG_TEMPORAL) != 0) {
		vec2 len = bookLengths(imageLoad(uImg[IMG_BOOK0 + P.A.x], px).xy);
		imageStore(uImg[IMG_DHIST0 + P.A.x], px, vec4(c.rgb, len.x));
		imageStore(uImg[IMG_SHIST0 + P.A.x], px, vec4(s.rgb, len.y));
	}
}
)GLSL";

	inline const char* kDirect2 = R"GLSL(
const int B = 2, T = 12;
shared vec2 gG[T * T];
shared vec3 gSun[T * T];
void main() {
	int img = IMG_SUNH0 + P.A.x, g = IMG_FG0 + P.A.x;
	ivec2 origin = ivec2(gl_WorkGroupID.xy) * 8 - B;
	for (uint i = gl_LocalInvocationIndex; i < uint(T * T); i += 64u) {
		ivec2 q = clampPx(origin + ivec2(i % uint(T), i / uint(T)));
		gG[i] = imageLoad(uImg[g], q).xy;
		gSun[i] = imageLoad(uImg[img], q).rgb;
	}
	barrier();
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	int at = (int(gl_LocalInvocationID.y) + B) * T + int(gl_LocalInvocationID.x) + B;
	vec2 guide = gG[at];
	vec3 c = gSun[at];
	if (guide.y == 0.0) { imageStore(uImg[IMG_SUNF], px, vec4(c, 1.0)); return; }
	vec3 n = filterNormal(guide.x);
	float z = abs(guide.y), hash = filterHash(guide.y);
	bool planes = F.CamPos.w < 0.5 && !filterVolume(guide.x) && guide.y > 0.0;
	float m1 = 0.0, m2 = 0.0;
	for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) { float l = luma(gSun[at + y * T + x]); m1 += l; m2 += l * l; }
	float lc = luma(c), sd = sqrt(max(m2 / 9.0 - m1 * m1 / 81.0, 0.0));
	// No grain at all (full light, full shadow): as it is
	if (sd <= 1e-4 * lc + 1e-6) { imageStore(uImg[IMG_SUNF], px, vec4(c, 1.0)); return; }
	float phi = 1.0 / (sd * 1.2 + 0.01 * lc + 1e-4);
	vec3 ray0 = F.Ray0.xyz + F.RayDX.xyz * (float(px.x) + 0.5) + F.RayDY.xyz * (float(px.y) + 0.5);
	float plane = dot(ray0, n) * inversesqrt(dot(ray0, ray0)) * z, zScale = 1.0 / (z * 0.0025 + 1e-3);
	vec4 sum = vec4(0.0);
	for (int y = -2; y <= 2; y++)
		for (int x = -2; x <= 2; x++) {
			int k = at + y * T + x;
			vec2 gq = gG[k];
			ivec2 q = px + ivec2(x, y);
			if (filterHash(gq.y) != hash || any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ivec2(F.Size.xy)))) continue;
			float e = float(x * x + y * y) * 0.3 + abs(luma(gSun[k]) - lc) * phi;
			if (planes) {
				vec3 rq = ray0 + F.RayDX.xyz * float(x) + F.RayDY.xyz * float(y);
				e += abs(dot(rq, n) * inversesqrt(dot(rq, rq)) * abs(gq.y) - plane) * zScale;
			}
			float w = exp2(64.0 * log2(max(dot(n, filterNormal(gq.x)), 1e-4)) - 1.442695 * e);
			sum += vec4(gSun[k], 1.0) * w;
		}
	imageStore(uImg[IMG_SUNF], px, vec4(sum.a > 0.0 ? sum.rgb / sum.a : c, 1.0));
}
)GLSL";

	// Output, entity and depth into the view's attachments
	inline const char* kPresentVS = R"GLSL(
#version 450
layout(location = 0) out vec2 vUV;
void main() {
	vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
	vUV = p;
	gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";
	inline const char* kPresentFS = R"GLSL(
#version 450
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 oColor;
layout(location = 1) out int oEntity;
layout(set = 0, binding = 0) uniform sampler2D uColor;
layout(set = 0, binding = 1) uniform sampler2D uAux;
layout(push_constant) uniform Push { vec4 A; vec4 B; vec4 C; ivec4 Flags; } P;
void main() {
	oColor = textureLod(uColor, vUV, 0.0);
	vec2 aux = texelFetch(uAux, ivec2(vUV * P.A.xy), 0).rg;   // (traced size)
	gl_FragDepth = aux.r;
	oEntity = floatBitsToInt(aux.g);
}
)GLSL";

}
