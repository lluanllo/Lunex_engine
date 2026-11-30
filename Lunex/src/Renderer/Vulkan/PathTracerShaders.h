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
const float PI = 3.14159265359;

struct Vertex { vec3 P; vec3 N; vec2 UV; vec3 T; vec3 B; int E; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer VertexRef { Vertex v[]; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer IndexRef { uvec3 i[]; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer ParamRef { vec4 v[]; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer CdfRef { float c[]; };

struct Instance {
	mat4 Model; mat4 ModelInv; mat4 PrevModel;
	VertexRef Vertices; IndexRef Indices; VertexRef PrevVertices; ParamRef Params; CdfRef Cdf;
	int Material; int Entity; int Light; int Group;
	uint Tex[12];
};
struct EmissiveLight { int Instance; uint Triangles; float Cdf; float Prob; };
struct Light { vec4 PosRange; vec4 DirType; vec4 Color; vec4 Cone; vec4 Axis; };   // Cone.w: 1 = no shadows, Axis.w: radius of the mesh around the light
struct Material { vec4 Albedo; vec4 Emission; vec4 Params; ivec4 Maps; ivec4 Maps2; vec4 UV; vec4 Subsurface; vec4 Extra; };

#ifdef PT_TRACE
layout(set = 0, binding = 0) uniform accelerationStructureEXT uScene;
#endif
layout(set = 0, binding = 1, scalar) readonly buffer FrameData {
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
} F;
const int FLAG_TINTED_SHADOWS = 1;
const int FLAG_NO_EMISSIVE_LIGHT = 2;
layout(set = 0, binding = 2, scalar) readonly buffer LightB { Light L[]; };
layout(set = 0, binding = 3, scalar) readonly buffer InstanceB { Instance I[]; };
layout(set = 0, binding = 4, scalar) readonly buffer MaterialB { Material M[]; };
layout(set = 0, binding = 5, scalar) readonly buffer EmissiveB { EmissiveLight EL[]; };
layout(set = 0, binding = 6) uniform sampler2D uEnv;
layout(set = 0, binding = 7, scalar) readonly buffer EnvB { float EnvCdf[]; };   // marginal (h), then conditional rows (w each)
layout(set = 0, binding = 8) uniform image2D uImg[32];
layout(set = 0, binding = 9) uniform sampler2D uTexImg[32];
layout(set = 1, binding = 0) uniform sampler2D uTextures[];

const int IMG_DIFF = 0, IMG_SPEC = 1, IMG_EMIT = 2, IMG_DALB = 3, IMG_SALB = 4, IMG_GUIDE0 = 5, IMG_GUIDE1 = 6, IMG_MOTION = 7;
const int IMG_DHIST0 = 8, IMG_DHIST1 = 9, IMG_SHIST0 = 10, IMG_SHIST1 = 11, IMG_MOM0 = 12, IMG_MOM1 = 13;
const int IMG_DFIL0 = 14, IMG_DFIL1 = 15, IMG_SFIL0 = 16, IMG_SFIL1 = 17, IMG_ACCUM = 18, IMG_TAA0 = 19, IMG_TAA1 = 20, IMG_OUT = 21, IMG_AUX = 22;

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
uint packDir(vec3 n) { return packSnorm2x16(octEncode(n)); }
vec3 unpackDir(uint p) { return octDecode(unpackSnorm2x16(p)); }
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
struct ShadowPayload { vec3 T; int hit; uint seed; };
struct EmissionQuery { vec3 value; int inst; vec3 from; int prim; vec2 bary; };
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
		gN[k] = n / max(length(n), 1e-12);
		gT[k] = t / max(length(t), 1e-12);
		gB[k] = b / max(length(b), 1e-12);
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
		rayQueryInitializeEXT(q, uScene, gl_RayFlagsNoOpaqueEXT, 0xFF, offsetRay(gPos, n), 0.0, d, dist > 0.0 ? dist : 1e6);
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
		rayQueryInitializeEXT(q, uScene, gl_RayFlagsNoOpaqueEXT, 0xFF, o, 0.0, -axis, 2.0 * radius);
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
	rayQueryInitializeEXT(q, uScene, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF, offsetRay(p, n), 0.0, d, tmax);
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
	gFragCoord = vec4((vec2(gl_LaunchIDEXT.xy) + 0.5) / F.Jitter.w, 0.5, 1.0);
	lnxInterpolate(bary);
}

#if defined(STAGE_CHIT)
void main() {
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
	vec3 tangent = b.Anisotropy > 0.0 ? finite(b.Tangent) : gTBN[0];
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
		if ((F.Quality.z & FLAG_TINTED_SHADOWS) == 0) trans = 0.0;
		float f0 = min(0.08 * max(b.Specular, 0.0), 1.0);
		trans *= 1.0 - (f0 + (1.0 - f0) * pow(1.0 - min(abs(dot(normalize(b.Normal), gRayD)), 1.0), 5.0));
	}
	shadow.T *= mix(vec3(1.0), clamp(b.BaseColor, 0.0, 1.0) * trans, alpha);
	if (max3(shadow.T) > 0.004) ignoreIntersectionEXT;
}
#elif defined(STAGE_CALL)
void main() {
	gSeed = 1u;
	gPass = 1;
	vec3 w = vec3(1.0 - query.bary.x - query.bary.y, query.bary);
	gCone = 0.01; gRayKind = RAY_DIFFUSE; gRayO = query.from;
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
	// LIGHT TRANSPORT
	// ============================================================================

	inline const char* kBsdf = R"GLSL(
layout(location = 0) rayPayloadEXT HitPayload payload;
layout(location = 1) rayPayloadEXT ShadowPayload shadow;
layout(location = 2) callableDataEXT EmissionQuery query;

// ---- Random numbers: Owen scrambled Sobol, 4 dimensions at a time (Burley 2020) ----
const uint SOBOL[48] = uint[](
	0x80000000u, 0xc0000000u, 0xa0000000u, 0xf0000000u, 0x88000000u, 0xcc000000u, 0xaa000000u, 0xff000000u, 0x80800000u, 0xc0c00000u, 0xa0a00000u, 0xf0f00000u, 0x88880000u, 0xcccc0000u, 0xaaaa0000u, 0xffff0000u,
	0x80000000u, 0xc0000000u, 0x60000000u, 0x90000000u, 0xe8000000u, 0x5c000000u, 0x8e000000u, 0xc5000000u, 0x68800000u, 0x9cc00000u, 0xee600000u, 0x55900000u, 0x80680000u, 0xc09c0000u, 0x60ee0000u, 0x90550000u,
	0x80000000u, 0xc0000000u, 0x20000000u, 0x50000000u, 0xf8000000u, 0x74000000u, 0xa2000000u, 0x93000000u, 0xd8800000u, 0x25400000u, 0x59e00000u, 0xe6d00000u, 0x78080000u, 0xb40c0000u, 0x82020000u, 0xc3050000u);
uint gPixelSeed, gIndex, gDim;
uint laineKarras(uint x, uint seed) { x += seed; x ^= x * 0x6c50b47cu; x ^= x * 0xb82f1e52u; x ^= x * 0xc7afe638u; x ^= x * 0x8d22f6e6u; return x; }
uint owen(uint x, uint seed) { return bitfieldReverse(laineKarras(bitfieldReverse(x), seed)); }
vec4 rnd4() {
	uint seed = hashU(gPixelSeed + gDim * 0x9e3779b9u);
	gDim++;
	uint idx = owen(gIndex, seed) & 0xFFFFu;
	uvec4 x = uvec4(bitfieldReverse(idx), 0u, 0u, 0u);
	for (int b = 0; b < 16; b++) {
		uint m = 0u - ((idx >> b) & 1u);
		x.y ^= SOBOL[b] & m; x.z ^= SOBOL[16 + b] & m; x.w ^= SOBOL[32 + b] & m;
	}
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
	s.T = dot(s.T, s.T) > 1e-8 ? normalize(s.T) : s.T;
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
struct Sample { vec3 L; vec3 weight; float pdf; int lobe; bool delta; bool ok; };

Sample sampleBsdf(Surf s, vec4 u) {
	Sample r = Sample(vec3(0.0), vec3(0.0), 0.0, LOBE_DIFFUSE, false, false);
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
	r.ok = true;
	return r;
}
)GLSL";

	inline const char* kLights = R"GLSL(
// ---- Shadow ray: how much light arrives (colored by glass) ----
vec3 visibility(vec3 p, vec3 ng, vec3 d, float tmax) {
	shadow.T = vec3(1.0);
	shadow.hit = 1;
	shadow.seed = hashCombine(gPixelSeed, gDim + gIndex * 64u);
	vec3 o = offsetRay(p, dot(ng, d) >= 0.0 ? ng : -ng);
	traceRayEXT(uScene, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsSkipClosestHitShaderEXT, 0xFF, 1, 2, 1, o, 0.0, d, tmax, 1);
	return shadow.hit != 0 ? vec3(0.0) : shadow.T;
}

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
	float pm = EnvCdf[y] - (y > 0 ? EnvCdf[y - 1] : 0.0);
	int row = h + y * w;
	float pc = EnvCdf[row + x] - (x > 0 ? EnvCdf[row + x - 1] : 0.0);
	float st = sin(PI * (float(y) + 0.5) / float(h));
	return pm * pc * float(w * h) / (2.0 * PI * PI * max(st, 1e-4));
}
int cdfFind(int first, int count, float u) {
	int lo = 0, hi = count - 1;
	while (lo < hi) { int mid = (lo + hi) >> 1; if (EnvCdf[first + mid] < u) lo = mid + 1; else hi = mid; }
	return lo;
}
vec3 envSample(vec2 u, vec2 v, out float pdf) {
	int w = int(F.EnvDist.x), h = int(F.EnvDist.y);
	int y = cdfFind(0, h, u.x), x = cdfFind(h + y * w, w, u.y);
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
// Density (solid angle from `from`) of choosing this point of an emissive triangle
float emissivePdf(int inst, int prim, vec3 from, vec3 P) {
	Instance o = I[inst];
	if (o.Light < 0) return 0.0;
	float tri = o.Cdf.c[prim] - (prim > 0 ? o.Cdf.c[prim - 1] : 0.0);
	vec3 p0, p1, p2;
	emissiveTriangle(o, prim, p0, p1, p2);
	vec3 n = cross(p1 - p0, p2 - p0);
	float area2 = length(n);
	vec3 v = P - from;
	float d2 = dot(v, v);
	float c = abs(dot(n / max(area2, 1e-20), v)) / sqrt(max(d2, 1e-20));
	return EL[o.Light].Prob * tri * d2 / max(0.5 * area2 * c, 1e-12);
}
float powerHeuristic(float a, float b) { float a2 = a * a; return a2 / max(a2 + b * b, 1e-20); }

// Direct light at a surface: up to 3 shadow rays, traced once the surface is not needed any more
// (what is alive across a trace call is saved and restored). `all`: every kind of light, or one at random
struct ShadowJob { vec3 d; float tmax; vec3 D; vec3 S; int inst; int prim; vec2 bary; };
ShadowJob gJobs[3];
int gJobCount;
void addJob(vec3 d, float tmax, vec3 D, vec3 S, int inst, int prim, vec2 bary) { gJobs[gJobCount] = ShadowJob(d, tmax, D, S, inst, prim, bary); gJobCount++; }
void directLight(Surf s, bool all, out float categoryProb) {
	gJobCount = 0;
	bool hasP = F.Counts.x > 0, hasE = F.Counts.y > 0 && (F.Quality.z & FLAG_NO_EMISSIVE_LIGHT) == 0, hasS = F.Env.z > 0.5 && F.EnvDist.z > 0.0;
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

	if (hasP) {
		// One light, chosen by what it gives here
		int count = F.Counts.x, m = min(count, 16);
		float sum = 0.0, chosenW = 0.0, x = u.x;
		int chosen = -1;
		uint h = hashCombine(gPixelSeed, gIndex * 977u + gDim);
		for (int k = 0; k < m; k++) {
			int i = k;
			if (count > 16) { h = hashU(h + uint(k)); i = int(h % uint(count)); }
			vec3 d;
			float dist;
			vec3 Li = punctualLight(L[i], s.P, d, dist);
			if (max3(Li) <= 0.0) continue;
			Eval e = evalBsdf(s, d, true);
			float w = luma((e.diff + e.spec) * Li);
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
			vec3 k = Li * (sum / chosenW * float(count) / float(m) * scale);
			addJob(ds, l.Cone.w > 0.5 ? -1.0 : distS, e.diff * k, e.spec * k, -1, 0, vec2(0.0));   // tmax < 0: no shadows
		}
	}
	if (hasE) {
		vec4 v = rnd4();
		int lo = 0, hi = F.Counts.y - 1;
		while (lo < hi) { int mid = (lo + hi) >> 1; if (EL[mid].Cdf < v.x) lo = mid + 1; else hi = mid; }
		EmissiveLight el = EL[lo];
		Instance o = I[el.Instance];
		int tl = 0, th = int(el.Triangles) - 1;
		while (tl < th) { int mid = (tl + th) >> 1; if (o.Cdf.c[mid] < v.y) tl = mid + 1; else th = mid; }
		vec3 p0, p1, p2;
		emissiveTriangle(o, tl, p0, p1, p2);
		float r = sqrt(v.z);
		vec2 b = vec2(r * (1.0 - v.w), r * v.w);
		vec3 q = p0 * (1.0 - b.x - b.y) + p1 * b.x + p2 * b.y;
		vec3 d = q - s.P;
		float dist = length(d);
		d /= max(dist, 1e-6);
		Eval e = evalBsdf(s, d, false);
		float pdf = emissivePdf(el.Instance, tl, s.P, q);
		if (pdf > 0.0 && max3(e.diff + e.spec) > 0.0 && !(el.Instance == s.inst && tl == s.prim)) {
			float k = powerHeuristic(pdf * categoryProb, e.pdf) / pdf * scale * F.Params.w;
			addJob(d, max(dist * 0.9995 - 1e-4, 0.0), e.diff * k, e.spec * k, el.Instance, tl, b);
		}
	}
	if (hasS) {
		vec4 v = rnd4();
		float pdf;
		vec3 d = envSample(v.xy, v.zw, pdf);
		Eval e = evalBsdf(s, d, false);
		if (pdf > 0.0 && max3(e.diff + e.spec) > 0.0) {
			vec3 k = envSky(d, 0.0) * (powerHeuristic(pdf * categoryProb, e.pdf) / pdf * scale);
			addJob(d, 1e7, e.diff * k, e.spec * k, -1, 0, vec2(0.0));
		}
	}
}

void traceJobs(vec3 P, vec3 Ng, out vec3 D, out vec3 S) {
	D = vec3(0.0);
	S = vec3(0.0);
	for (int i = 0; i < gJobCount; i++) {
		ShadowJob j = gJobs[i];
		vec3 vis = j.tmax < 0.0 ? vec3(1.0) : visibility(P, Ng, j.d, j.tmax);
		if (max3(vis) <= 0.0) continue;
		if (j.inst >= 0) {
			// What the emitter gives at that point
			query.inst = j.inst; query.prim = j.prim; query.bary = j.bary; query.from = P; query.value = vec3(0.0);
			executeCallableEXT(I[j.inst].Group, 2);
			vis *= query.value;
		}
		D += j.D * vis;
		S += j.S * vis;
	}
}

// ---- Subsurface: random walk inside the object (Chiang et al.), ray queries against its own mesh ----
bool walkStep(int inst, vec3 o, vec3 d, float tmax, out float t, out vec3 n) {
	rayQueryEXT q;
	rayQueryInitializeEXT(q, uScene, gl_RayFlagsOpaqueEXT, 0xFF, o, 0.0, d, tmax);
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

void trace(vec3 o, vec3 d, uint kind, float cone, float spread, bool first) {
	payload.t = -1.0;
	payload.d[0] = kind;
	payload.d[1] = floatBitsToUint(cone);
	payload.d[2] = floatBitsToUint(spread);
	payload.d[3] = hashCombine(gPixelSeed, gIndex * 131u + gDim);
#ifdef REORDER
	if (first) { traceRayEXT(uScene, gl_RayFlagsNoneEXT, 0xFF, 0, 2, 0, o, 0.0, d, 1e7, 0); return; }
	hitObjectNV ho;
	hitObjectTraceRayNV(ho, uScene, gl_RayFlagsNoneEXT, 0xFF, 0, 2, 0, o, 0.0, d, 1e7, 0);
	reorderThreadNV(ho);
	hitObjectExecuteShaderNV(ho, 0);
#else
	traceRayEXT(uScene, gl_RayFlagsNoneEXT, 0xFF, 0, 2, 0, o, 0.0, d, 1e7, 0);
#endif
}

)GLSL";

	inline const char* kRaygenMain = R"GLSL(
void main() {
	ivec2 px = ivec2(gl_LaunchIDEXT.xy);
	int spp = max(F.Quality.y, 1);
	vec3 sumD = vec3(0.0), sumS = vec3(0.0), sumE = vec3(0.0);
	float sumEmit = 0.0, hitD = 0.0, hitS = 0.0;
	vec3 debug = vec3(0.0);
	int guideImg = (F.Counts.w & 1) == 0 ? IMG_GUIDE0 : IMG_GUIDE1;
	// What the filter needs is written as soon as it is known (nothing to keep alive while tracing)
	imageStore(uImg[IMG_DALB], px, vec4(0.02));
	imageStore(uImg[IMG_SALB], px, vec4(0.02, 0.02, 0.02, 1.0));
	imageStore(uImg[guideImg], px, vec4(0.0, 0.0, 1e6, 0.0));
	imageStore(uImg[IMG_MOTION], px, vec4(0.0));
	gPixelSeed = hashU(uint(px.x) + uint(px.y) * 65537u);

	for (int smp = 0; smp < spp; smp++) {
		gIndex = uint(F.Accum.x + smp);
		gDim = 0u;
		vec4 u0 = rnd4();
		// Same sub-pixel offset for the whole image in real time (TAA), free when accumulating
		vec2 jitter = F.Accum.z != 0 ? u0.xy - 0.5 : F.Jitter.xy;
		vec3 o, d;
		cameraRay(vec2(px) + 0.5 + jitter, u0, o, d);

		vec3 T = vec3(1.0), D = vec3(0.0), S = vec3(0.0), E = vec3(0.0);
		float emitted = 0.0;
		bool primary = true;      // nothing but straight-through surfaces so far
		int channel = 0;          // 1 diffuse, 2 specular
		float lastPdf = -1.0;     // < 0: emission counts whole (camera, mirrors, refraction)
		float lastCategory = 1.0;
		vec3 lastP = o;
		bool suppress = false, scattered = false;
		vec3 volA = vec3(0.0), volS = vec3(0.0), volE = vec3(0.0);
		float volG = 0.0;
		bool inVolume = false;
		float cone = F.PixelCone.x, spread = F.PixelCone.y;
		uint kind = RAY_CAMERA;
		uint diffuseDepth = 0u, glossyDepth = 0u, straightDepth = 0u, transDepth = 0u;
		int depth = 0;
		float firstHit = 0.0;

		for (int seg = 0; seg < F.Quality.x + 24; seg++) {
			uint rayBits = kind | (uint(min(depth, 255)) << 8) | (min(diffuseDepth, 15u) << 16) | (min(glossyDepth, 15u) << 20) | (min(straightDepth, 15u) << 24) | (min(transDepth, 15u) << 28);
			trace(o, d, rayBits, cone, spread, seg == 0);
			float tHit = payload.t < 0.0 ? 1e6 : payload.t;
			if (depth == 1 && firstHit == 0.0) firstHit = min(tHit, 1000.0);

			// ---- Volume between surfaces ----
			if (inVolume) {
				vec3 sigmaT = volA + volS;
				if (max3(volS) > 0.0) {
					vec4 uv = rnd4();
					int ch = min(int(uv.x * 3.0), 2);
					float dist = sigmaT[ch] > 1e-6 ? -log(max(1.0 - uv.y, 1e-7)) / sigmaT[ch] : 1e9;
					vec3 tr = exp(-sigmaT * min(dist, tHit));
					if (max3(volE) > 0.0) {
						vec3 gl = T * volE * (1.0 - tr) / max(sigmaT, vec3(1e-4));
						if (channel == 1) D += gl; else if (channel == 2) S += gl; else E += gl;
					}
					if (dist < tHit) {
						T *= volS * tr / max((sigmaT.r * tr.r + sigmaT.g * tr.g + sigmaT.b * tr.b) / 3.0, 1e-8);
						vec3 p = o + d * dist;
						if (primary) {
							vec4 pc = F.PrevViewProj * vec4(p, 1.0), cc = F.ViewProj * vec4(p, 1.0);
							if (smp == 0) {
								imageStore(uImg[guideImg], px, vec4(octEncode(-d), distance(p, F.CamPos.xyz), 0.5));
								imageStore(uImg[IMG_DALB], px, vec4(1.0));
								imageStore(uImg[IMG_SALB], px, vec4(1.0));
								imageStore(uImg[IMG_MOTION], px, vec4(pc.xy / pc.w * 0.5 - cc.xy / cc.w * 0.5, distance(p, F.PrevCamPos.xyz), 1.0));
							}
							primary = false;
							channel = 1;
						}
						// In-scattering: one punctual light, the sky by chance (isotropic + HG phase)
						Surf v;
						v.P = p; v.Ng = -d; v.inst = -1; v.prim = -1;
						if (F.Counts.x > 0) {
							vec4 ul = rnd4();
							int li = min(int(ul.x * float(F.Counts.x)), F.Counts.x - 1);
							vec3 ld; float ldist;
							vec3 Li = punctualLight(L[li], p, ld, ldist);
							if (max3(Li) > 0.0) {
								softenLight(L[li], p, ul.yz, ld, ldist);
								float c = dot(d, ld), g = volG;
								float phase = (1.0 - g * g) / (4.0 * PI * pow(max(1.0 + g * g - 2.0 * g * c, 1e-4), 1.5));
								vec3 tl = exp(-sigmaT * 0.0);
								vec3 k = T * Li * visibility(p, ld, ld, ldist) * (phase * float(F.Counts.x)) * tl;
								k = clampLuma(safe(k), F.Params.x);
								if (channel == 1) D += k; else S += k;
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
						scattered = true;
						suppress = false;
						depth++;
						kind = RAY_DIFFUSE | RAY_REFLECTION;
						if (depth > F.Quality.x) break;
						float q = clamp(max3(T), 0.05, 0.95);
						if (depth > 3) { if (rnd4().x > q) break; T /= q; }
						continue;
					}
					T *= tr / max((tr.r + tr.g + tr.b) / 3.0, 1e-8);
				}
				else {
					vec3 tr = exp(-volA * tHit);
					if (max3(volE) > 0.0) {
						vec3 gl = T * volE * mix((1.0 - tr) / max(volA, vec3(1e-4)), vec3(min(tHit, 100.0)), lessThan(volA, vec3(1e-4)));
						if (channel == 1) D += gl; else if (channel == 2) S += gl; else E += gl;
					}
					T *= tr;
				}
			}

			// ---- Sky ----
			if (payload.t < 0.0) {
				if (primary) {
					vec3 c = F.Background.a > 0.5 ? envSky(d, 0.0) : F.Background.rgb;
					E += T * c;
					if (F.Background.a > 0.5) emitted = max(emitted, max3(T * c) * smoothstep(6.0, 16.0, max3(c)));
					if (smp == 0 && depth == 0) {
						vec4 pc = F.PrevViewProj * vec4(d, 0.0), cc = F.ViewProj * vec4(d, 0.0);
						if (F.CamPos.w < 0.5 && pc.w > 0.0 && cc.w > 0.0) imageStore(uImg[IMG_MOTION], px, vec4(pc.xy / pc.w * 0.5 - cc.xy / cc.w * 0.5, 1e6, 0.0));
					}
				}
				else if (!suppress) {
					vec3 c = envSky(d, 0.0) * F.EnvDist.w;
					float w = 1.0;
					if (lastPdf > 0.0 && F.EnvDist.z > 0.0 && F.Env.z > 0.5) w = powerHeuristic(lastPdf, envPdf(d) * lastCategory);
					vec3 k = safe(T * c * w);
					if (depth > 0) k = clampLuma(k, F.Params.x);
					if (channel == 1) D += k; else if (channel == 2) S += k; else E += k;
				}
				break;
			}

			Surf s = unpackSurface(payload, o, d);
			cone += spread * payload.t;

			// ---- Emission ----
			if (max3(s.emission) > 0.0) {
				float w = 1.0;
				bool counts = true;
				if (!primary) {
					if (suppress) counts = false;
					else if (scattered && (F.Quality.z & FLAG_NO_EMISSIVE_LIGHT) != 0) counts = false;
					else if (lastPdf > 0.0) {
						float lp = emissivePdf(s.inst, s.prim, lastP, s.P) * lastCategory;
						if (lp > 0.0) w = powerHeuristic(lastPdf, lp);
					}
					w *= scattered || lastPdf > 0.0 ? F.Params.w : 1.0;
				}
				if (counts) {
					vec3 k = safe(T * s.emission * w);
					if (primary) { E += k; emitted = max(emitted, max3(k)); }
					else {
						if (scattered) k = clampLuma(k, F.Params.x);
						else emitted = max(emitted, max3(k));
						if (channel == 1) D += k; else S += k;
					}
				}
			}

			lobeProbabilities(s);
			vec4 u = rnd4();

			// Fully transparent so far: the next surface is still the visible one
			bool invisible = primary && s.trans > 0.99 && !s.refr && (s.mirror || s.rough <= 0.05) && s.specScale <= 0.0 && max3(s.F0) <= 0.0;

			if (primary && !invisible && smp == 0) {
				float nv = clamp(dot(s.N, s.V), 0.0, 1.0);
				vec3 dAlb = s.diffuse * mix(vec3(1.0), s.sssAlbedo / max(s.diffuse, vec3(1e-3)), s.sssWeight * step(1e-3, max3(s.diffuse)));
				vec3 sAlb = envBRDF(s.F0, s.f90, s.rough, nv) + vec3(s.coat * 0.05) + s.sheen * s.sheenTint * 0.1;
				if (s.trans > 0.0) sAlb = mix(sAlb, vec3(1.0), s.trans);
				if (F.Quality.w > 0 && F.Quality.w < 7) dAlb = sAlb = vec3(1.0);
				// Tint of what is in front (colored transparent surfaces, absorption) is part of the albedo: the light behind filters clean
				vec3 tint = max(T, vec3(0.02));
				imageStore(uImg[IMG_DALB], px, vec4(max(dAlb * tint, vec3(0.02)), 0.0));
				imageStore(uImg[IMG_SALB], px, vec4(max(sAlb * tint, vec3(0.02)), s.mirror ? 0.0 : s.rough));
				imageStore(uImg[guideImg], px, vec4(octEncode(s.N), distance(s.P, F.CamPos.xyz), float(s.inst + 1)));
				Instance ins = I[s.inst];
				uvec3 idx = ins.Indices.i[s.prim];
				vec2 b = unpackUnorm2x16(payload.bary);
				vec3 prev = ins.PrevVertices.v[idx.x].P * (1.0 - b.x - b.y) + ins.PrevVertices.v[idx.y].P * b.x + ins.PrevVertices.v[idx.z].P * b.y;
				prev = (ins.PrevModel * vec4(prev, 1.0)).xyz;
				vec4 pc = F.PrevViewProj * vec4(prev, 1.0), cc = F.ViewProj * vec4(s.P, 1.0);
				imageStore(uImg[IMG_MOTION], px, vec4(pc.xy / pc.w * 0.5 - cc.xy / cc.w * 0.5, distance(prev, F.PrevCamPos.xyz), 1.0));
				switch (F.Quality.w) {
					case 1: debug = s.base; break;
					case 2: debug = s.N * 0.5 + 0.5; break;
					case 3: debug = vec3(s.rough, s.metallic, s.trans); break;
					case 4: debug = s.emission; break;
					case 5: debug = vec3(unpackUnorm2x16(payload.bary), 0.0); break;
					case 6: debug = vec3(hashU(uint(s.inst) * 3u + 1u) & 255u, hashU(uint(s.inst) * 7u + 2u) & 255u, hashU(uint(s.inst) * 11u + 3u) & 255u) / 255.0; break;
				}
			}
			if (depth >= F.Quality.x) break;

			// ---- Direct light ----
			vec3 nD, nS;
			float category = 1.0;
			gJobCount = 0;
			if (!invisible) directLight(s, depth == 0, category);

			// ---- Next direction ----
			Sample sm = sampleBsdf(s, u);
			vec3 hitP = s.P, hitNg = s.Ng, hitN = s.N, volA1 = s.volA, volS1 = s.volS, volE1 = s.volE;
			float volG1 = s.volG, hitRough = s.rough;
			bool hitFront = s.front, hitRefr = s.refr;
			vec3 sssA = s.sssAlbedo, sssR = s.sssRadius;
			int hitInst = s.inst;
			if (gJobCount > 0) {
				traceJobs(hitP, hitNg, nD, nS);
				if (primary) { D += safe(T * nD); S += safe(T * nS); }
				else {
					vec3 k = clampLuma(safe(T * (nD + nS)), F.Params.x);
					if (channel == 1) D += k; else S += k;
				}
			}
			if (!sm.ok) break;
			if (primary && !invisible) {
				channel = sm.lobe == LOBE_DIFFUSE || sm.lobe == LOBE_TRANSLUCENT || sm.lobe == LOBE_SUBSURFACE ? 1 : 2;
				primary = false;
			}
			bool through = sm.lobe == LOBE_TRANSMIT || sm.lobe == LOBE_STRAIGHT;
			if (sm.lobe == LOBE_SUBSURFACE) {
				vec3 P, N;
				vec3 w = subsurface(hitP, hitN, hitNg, hitInst, sssA, sssR, P, N);
				T *= w * sm.weight;
				if (max3(T) <= 0.0) break;
				// Leaves as diffuse light
				Surf e;
				e.inst = hitInst; e.prim = -1; e.metallic = 0.0; e.rough = 1.0; e.ax = e.ay = 1.0; e.ior = 1.5; e.refr = false; e.front = true; e.specScale = 0.0; e.base = vec3(1.0);
				e.P = P; e.N = N; e.Ng = N; e.V = N;
				basis(N, e.T, e.B);
				e.diffuse = vec3(1.0); e.F0 = vec3(0.0); e.f90 = 0.0; e.trans = 0.0; e.mirror = false; e.sssWeight = 0.0; e.translucent = 0.0; e.coat = 0.0; e.sheen = 0.0;
				e.pD = 1.0; e.pS = e.pT = e.pC = e.pH = e.pL = e.pX = 0.0;
				directLight(e, depth == 0, category);
				traceJobs(P, N, nD, nS);
				vec3 k = safe(T * nD);
				if (depth > 0) k = clampLuma(k, F.Params.x);
				if (channel == 1) D += k; else S += k;
				vec4 uc = rnd4();
				o = offsetRay(P, N);
				d = cosineSample(N, uc.xy);
				lastPdf = max(dot(N, d), 1e-4) / PI;
				lastP = P;
				kind = RAY_DIFFUSE | RAY_REFLECTION;
				diffuseDepth++;
				scattered = true;
				suppress = false;
				spread = max(spread, 0.25);
			}
			else {
				T *= sm.weight;
				o = offsetRay(hitP, through || sm.lobe == LOBE_TRANSLUCENT ? -hitNg : hitNg);
				d = sm.L;
				if (sm.lobe != LOBE_STRAIGHT) lastP = hitP;
				if (through) {
					// Refracted light is only found by following it (shadow rays go straight through glass,
					// so after a diffuse bounce they already counted it)
					if (sm.lobe == LOBE_TRANSMIT && hitRefr && scattered && (F.Quality.z & FLAG_TINTED_SHADOWS) != 0) suppress = true;
					if (sm.lobe == LOBE_STRAIGHT) { straightDepth++; kind = (kind & RAY_CAMERA) != 0u && primary ? kind : kind; }
					else {
						lastPdf = -1.0;
						kind = RAY_TRANSMISSION | (sm.delta ? RAY_SINGULAR : RAY_GLOSSY);
						transDepth++;
						if (!sm.delta) spread = max(spread, hitRough * hitRough * 0.5);
					}
					// Volume inside the object
					if (max3(volA1 + volS1 + volE1) > 0.0) {
						if (hitFront) { volA = volA1; volS = volS1; volE = volE1; volG = volG1; inVolume = true; }
						else inVolume = false;
					}
					else if (!hitFront) inVolume = false;
				}
				else if (sm.lobe == LOBE_SPECULAR) {
					lastPdf = sm.delta ? -1.0 : sm.pdf;
					kind = RAY_REFLECTION | (sm.delta ? RAY_SINGULAR : RAY_GLOSSY);
					glossyDepth++;
					if (!sm.delta) { suppress = false; scattered = scattered || hitRough > 0.25; spread = max(spread, hitRough * hitRough * 0.5); }
				}
				else {
					lastPdf = sm.pdf;
					kind = RAY_DIFFUSE | (sm.lobe == LOBE_TRANSLUCENT ? RAY_TRANSMISSION : RAY_REFLECTION);
					diffuseDepth++;
					scattered = true;
					suppress = false;
					spread = max(spread, 0.25);
				}
			}
			if (sm.lobe == LOBE_STRAIGHT) { if (straightDepth > 20u) break; }
			else {
				lastCategory = category;
				depth++;
			}
			// Russian roulette
			if (depth >= 1) {
				float q = clamp(max3(T) * (depth == 1 ? 1.5 : 1.0), 0.05, 1.0);
				if (q < 1.0) { if (rnd4().x > q) break; T /= q; }
			}
			if (max3(T) < 1e-5) break;
		}
		sumD += D; sumS += S; sumE += E;
		sumEmit += emitted;
		hitD += firstHit; hitS += firstHit;
	}
	float inv = 1.0 / float(spp);
	sumD *= inv; sumS *= inv; sumE *= inv; sumEmit *= inv;
	vec3 total = sumE + sumD + sumS;

	// Progressive image
	if (F.Accum.z != 0) {
		vec4 prev = F.Accum.y > 0 ? imageLoad(uImg[IMG_ACCUM], px) : vec4(0.0);
		float n = float(F.Accum.y);
		imageStore(uImg[IMG_ACCUM], px, (prev * n + vec4(total, sumEmit) * float(spp)) / (n + float(spp)));
	}
	if (F.Quality.w > 0 && F.Quality.w < 7) { sumE = debug; sumD = sumS = vec3(0.0); }
	if (F.Quality.w == 7) { sumE = vec3(0.0); sumS = vec3(0.0); }
	if (F.Quality.w == 8) { sumE = vec3(0.0); sumD = vec3(0.0); }
	imageStore(uImg[IMG_DIFF], px, vec4(sumD / imageLoad(uImg[IMG_DALB], px).rgb, hitD * inv));
	imageStore(uImg[IMG_SPEC], px, vec4(sumS / imageLoad(uImg[IMG_SALB], px).rgb, hitS * inv));
	imageStore(uImg[IMG_EMIT], px, vec4(sumE, sumEmit));

	// Depth and entity at the pixel center (picking, outline, 2D layers)
	{
		vec3 o, d;
		vec2 ndc = (vec2(px) + 0.5) * F.Size.zw * 2.0 - 1.0;
		vec4 a = F.InvViewProj * vec4(ndc, -1.0, 1.0), b = F.InvViewProj * vec4(ndc, 1.0, 1.0);
		o = a.xyz / a.w;
		d = normalize(b.xyz / b.w - o);
		rayQueryEXT q;
		rayQueryInitializeEXT(q, uScene, gl_RayFlagsOpaqueEXT, 0xFF, o, 0.0, d, 1e7);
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

	inline const char* kComputeHeader = R"GLSL(
layout(local_size_x = 8, local_size_y = 8) in;
layout(push_constant) uniform Push { ivec4 A; vec4 B; } P;
const int CUR = 0;
ivec2 clampPx(ivec2 p) { return clamp(p, ivec2(0), ivec2(F.Size.xy) - 1); }
)GLSL";

	// Temporal reprojection + moments. A.x frame parity, A.y history valid, A.z max history, A.w spec max history
	inline const char* kTemporal = R"GLSL(
bool taps(ivec2 px, vec2 uv, vec4 guide, float expected, int gPrev, out vec4 w, out ivec2 base) {
	vec2 p = uv * F.Size.xy - 0.5;
	base = ivec2(floor(p));
	vec2 f = p - vec2(base);
	w = vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);
	vec3 n = octDecode(guide.xy);
	for (int i = 0; i < 4; i++) {
		ivec2 q = base + ivec2(i & 1, i >> 1);
		if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ivec2(F.Size.xy)))) { w[i] = 0.0; continue; }
		vec4 g = imageLoad(uImg[gPrev], q);
		if (abs(g.z - expected) > 0.05 * expected + 0.02 || dot(octDecode(g.xy), n) < 0.7 || (guide.w > 0.5) != (g.w > 0.5)) w[i] = 0.0;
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
void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	int cur = P.A.x, prev = 1 - cur;
	vec4 d = imageLoad(uImg[IMG_DIFF], px), s = imageLoad(uImg[IMG_SPEC], px);
	vec4 guide = imageLoad(uImg[IMG_GUIDE0 + cur], px);
	vec4 motion = imageLoad(uImg[IMG_MOTION], px);
	float rough = imageLoad(uImg[IMG_SALB], px).a;
	vec4 dh = vec4(d.rgb, 1.0), sh = vec4(s.rgb, 1.0);
	vec2 ld = vec2(luma(d.rgb), luma(d.rgb) * luma(d.rgb)), ls = vec2(luma(s.rgb), luma(s.rgb) * luma(s.rgb));
	vec4 mom = vec4(ld, ls);
	if (guide.w > 0.0 && P.A.y != 0) {
		vec2 uv = (vec2(px) + 0.5) * F.Size.zw + motion.xy;
		vec4 w; ivec2 base;
		if (taps(px, uv, guide, motion.z, IMG_GUIDE0 + prev, w, base)) {
			vec4 hd = fetch(IMG_DHIST0 + prev, base, w);
			vec4 hm = fetch(IMG_MOM0 + prev, base, w);
			float len = min(hd.a + 1.0, float(P.A.z));
			float a = 1.0 / len;
			dh = vec4(mix(hd.rgb, d.rgb, a), len);
			mom.xy = mix(hm.xy, ld, max(a, 0.1));
			// Reflections move with what they reflect, not with the surface
			vec4 ws = w; ivec2 bs = base;
			bool ok = true;
			float cap = float(P.A.w);
			if (rough < 0.4) {
				vec4 nd = vec4((vec2(px) + 0.5) * F.Size.zw * 2.0 - 1.0, -1.0, 1.0);
				vec4 wp = F.InvViewProj * nd;
				vec3 ray = normalize(wp.xyz / wp.w - F.CamPos.xyz);
				if (F.CamPos.w < 0.5) {
					vec3 virt = F.CamPos.xyz + ray * (guide.z + min(s.a, 50.0) * (1.0 - rough / 0.4));
					vec4 pc = F.PrevViewProj * vec4(virt, 1.0);
					if (pc.w > 0.0) {
						vec2 vuv = pc.xy / pc.w * 0.5 + 0.5;
						ok = taps(px, vuv, guide, motion.z, IMG_GUIDE0 + prev, ws, bs);
					}
				}
				cap = min(cap, mix(10.0, cap, rough / 0.4));
			}
			if (ok) {
				vec4 hs = fetch(IMG_SHIST0 + prev, bs, ws);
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
				float lenS = min(hs.a + 1.0, cap);
				float as = 1.0 / lenS;
				sh = vec4(mix(hs.rgb, s.rgb, as), lenS);
				mom.zw = mix(hm.zw, ls, max(as, 0.1));
			}
		}
	}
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
	imageStore(uImg[IMG_DHIST0 + cur], px, dh);
	imageStore(uImg[IMG_SHIST0 + cur], px, sh);
	imageStore(uImg[IMG_MOM0 + cur], px, mom);
	imageStore(uImg[IMG_DFIL0], px, vec4(dh.rgb, var.x));
	imageStore(uImg[IMG_SFIL0], px, vec4(sh.rgb, var.y));
}
)GLSL";

	// Edge-avoiding wavelet filter. A.x parity, A.y step, A.z source (0/1), A.w 1 = first pass (feeds the history)
	inline const char* kAtrous = R"GLSL(
const float K[3] = float[](0.375, 0.25, 0.0625);
void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	int src = P.A.z, dst = 1 - src, g = IMG_GUIDE0 + P.A.x;
	vec4 c = imageLoad(uImg[IMG_DFIL0 + src], px), s = imageLoad(uImg[IMG_SFIL0 + src], px);
	vec4 guide = imageLoad(uImg[g], px);
	if (guide.w <= 0.0) { imageStore(uImg[IMG_DFIL0 + dst], px, c); imageStore(uImg[IMG_SFIL0 + dst], px, s); return; }
	vec3 n = octDecode(guide.xy);
	float rough = imageLoad(uImg[IMG_SALB], px).a;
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
	float specPow = mix(2048.0, 64.0, clamp(rough * 2.0, 0.0, 1.0));
	float specReach = rough < 0.045 ? 0.0 : clamp(rough * 3.0, 0.15, 1.0);   // mirrors stay sharp
	vec4 sumD = vec4(0.0), sumS = vec4(0.0);
	float wD = 0.0, wS = 0.0;
	for (int y = -2; y <= 2; y++)
		for (int x = -2; x <= 2; x++) {
			ivec2 q = px + ivec2(x, y) * P.A.y;
			if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ivec2(F.Size.xy)))) continue;
			float k = K[abs(x)] * K[abs(y)];
			vec4 gq = imageLoad(uImg[g], q);
			if (gq.w <= 0.0) continue;
			vec3 nq = octDecode(gq.xy);
			float nn = max(dot(n, nq), 0.0);
			float dist = float(max(abs(x), abs(y)) * P.A.y);
			float wz = exp(-abs(gq.z - guide.z) / (guide.z * 0.004 * dist + 1e-3));
			vec4 cq = imageLoad(uImg[IMG_DFIL0 + src], q), sq = imageLoad(uImg[IMG_SFIL0 + src], q);
			float rq = imageLoad(uImg[IMG_SALB], q).a;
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
	if (P.A.w != 0) {
		imageStore(uImg[IMG_DHIST0 + P.A.x], px, vec4(c.rgb, lenD));
		if (specReach > 0.0) imageStore(uImg[IMG_SHIST0 + P.A.x], px, vec4(s.rgb, lenS));
	}
}
)GLSL";

	// Final image. A.x parity, A.y filtered image (0/1, -1 = the noisy one), A.z TAA history valid,
	// B.x weight of the accumulated image, B.y 1 = debug view
	inline const char* kResolve = R"GLSL(
vec3 tonemap(vec3 c) { return c / (1.0 + max3(c)); }
vec3 untonemap(vec3 c) { return c / max(1.0 - max3(c), 1e-3); }
vec4 composite(ivec2 px) {
	vec4 e = imageLoad(uImg[IMG_EMIT], px);
	vec3 d, s;
	if (P.A.y >= 0) { d = imageLoad(uImg[IMG_DFIL0 + P.A.y], px).rgb; s = imageLoad(uImg[IMG_SFIL0 + P.A.y], px).rgb; }
	else { d = imageLoad(uImg[IMG_DIFF], px).rgb; s = imageLoad(uImg[IMG_SPEC], px).rgb; }
	vec3 c = e.rgb + d * imageLoad(uImg[IMG_DALB], px).rgb + s * imageLoad(uImg[IMG_SALB], px).rgb;
	return vec4(c, e.a);
}
void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(F.Size.xy)))) return;
	int cur = P.A.x, prev = 1 - cur;
	float wa = P.B.x;
	vec4 result = vec4(0.0);
	if (wa <= 1.0) {
		vec4 c = composite(px);
		if (P.B.y > 0.5) { imageStore(uImg[IMG_OUT], px, vec4(c.rgb, 0.0)); return; }
		vec3 t = tonemap(c.rgb), m1 = vec3(0.0), m2 = vec3(0.0);
		// Motion of the nearest surface around
		vec2 motion = imageLoad(uImg[IMG_MOTION], px).xy;
		float nearest = 1e9;
		for (int y = -1; y <= 1; y++)
			for (int x = -1; x <= 1; x++) {
				ivec2 q = clampPx(px + ivec2(x, y));
				vec3 n = tonemap(composite(q).rgb);
				m1 += n; m2 += n * n;
				float z = imageLoad(uImg[IMG_GUIDE0 + cur], q).z;
				if (z < nearest) { nearest = z; motion = imageLoad(uImg[IMG_MOTION], q).xy; }
			}
		m1 /= 9.0;
		vec3 sd = sqrt(max(m2 / 9.0 - m1 * m1, vec3(0.0)));
		vec2 uv = (vec2(px) + 0.5) * F.Size.zw + motion;
		if (P.A.z != 0 && all(greaterThan(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0)))) {
			vec4 h = textureLod(uTexImg[IMG_TAA0 + prev], uv, 0.0);
			vec3 ht = clamp(h.rgb, m1 - sd * 1.25, m1 + sd * 1.25);
			float speed = length(motion * F.Size.xy);
			t = mix(ht, t, mix(0.08, 0.2, clamp(speed * 0.1, 0.0, 1.0)));
			c.a = mix(h.a, c.a, 0.1);
		}
		imageStore(uImg[IMG_TAA0 + cur], px, vec4(t, c.a));
		result = vec4(untonemap(t), c.a);
	}
	if (wa > 0.0) {
		vec4 a = imageLoad(uImg[IMG_ACCUM], px);
		result = wa >= 1.0 ? a : mix(result, a, wa);
	}
	// Alpha: part of the pixel that is emitted light (bloom source)
	imageStore(uImg[IMG_OUT], px, vec4(result.rgb, clamp(result.a / max(max3(result.rgb), 1e-4), 0.0, 1.0)));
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
void main() {
	oColor = textureLod(uColor, vUV, 0.0);
	vec2 aux = texelFetch(uAux, ivec2(vUV * vec2(textureSize(uAux, 0))), 0).rg;
	gl_FragDepth = aux.r;
	oEntity = floatBitsToInt(aux.g);
}
)GLSL";

}
