// Radiance cache: insertion of new samples
// Needs: cache.glsl (included before by the stage)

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
