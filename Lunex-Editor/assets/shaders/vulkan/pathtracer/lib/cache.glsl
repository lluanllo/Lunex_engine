// Radiance cache: lookup
// World space hash grid with the light that leaves rough surfaces (without their emission).
// Sparse paths feed it, every path of the image may end in it
// Needs: common.glsl (included before by the stage)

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
