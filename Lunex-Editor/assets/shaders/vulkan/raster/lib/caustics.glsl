// Caustics of raster views: the photon map the path tracer fills for them (Lighting/TracedLight,
// pathtracer/rt/caustics.rgen: the light that glass and polished metal focus, in a hashed grid of cells).
// The lookup of pathtracer/lib/caustics.glsl, for the diffuse light only
// Needs: frame.glsl, octahedral.glsl (included before)

layout(set = 0, binding = 15, std430) readonly buffer CausticCells { uint CC[]; };        // per cell: first photon + 1, count; then the total, then a bit per block of 8^3 cells
layout(set = 0, binding = 16, std430) readonly buffer CausticPhotons { uvec4 CPh[]; };    // two per photon: position, power rg | power b, direction to the light, normal, next + 1
layout(set = 0, binding = 17, std430) readonly buffer CausticMapParams { vec4 CausticParams; };   // radius (0: no photons), cells per unit, photons

const uint CAUSTIC_CELLS = 1u << 18, CAUSTIC_VISITS = 32u;

uint CausticHash(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
uint CausticCell(ivec3 c) {
	uint h = CausticHash(uint(c.x) + 0x9E3779B9u);
	h = CausticHash(h ^ (uint(c.y) * 0x85EBCA6Bu));
	return CausticHash(h ^ (uint(c.z) * 0xC2B2AE35u)) & (CAUSTIC_CELLS - 1u);
}
vec3 CausticDir(uint packed) { return OctDecode(unpackSnorm2x16(packed)); }

// Light the photons bring to a surface at P facing N: a diffuse surface sends back albedo / PI of it. A few photons
// alone are noise of one frame (the path tracer spreads them over many): left out
vec3 CausticIrradiance(vec3 P, vec3 N) {
	if (F.Caustics.x < 0.5) return vec3(0.0);
	vec4 map = CausticParams;
	float r = map.x;
	if (r <= 0.0) return vec3(0.0);
	// One bit per block of 8 x 8 x 8 cells with photons around: nothing to look up almost everywhere
	uint block = CausticCell(ivec3(floor(P * map.y * 0.125)) ^ ivec3(0x2F61, 0x5A13, 0x39C7));
	if ((CC[CAUSTIC_CELLS * 2u + 4u + (block >> 5)] & (1u << (block & 31u))) == 0u) return vec3(0.0);
	ivec3 first = ivec3(floor((P - r) * map.y));
	float norm = 2.0 / (PI * r * r * map.z);
	vec3 E = vec3(0.0);
	uint found = 0u;
	for (int k = 0; k < 8; k++) {
		ivec3 c = first + ivec3(k & 1, (k >> 1) & 1, k >> 2);
		uint cell = CausticCell(c), at = CC[cell * 2u];
		if (at == 0u) continue;
		vec3 sum = vec3(0.0);
		uint seen = 0u;
		while (at != 0u && seen < CAUSTIC_VISITS) {
			uvec4 a = CPh[(at - 1u) * 2u], b = CPh[(at - 1u) * 2u + 1u];
			at = b.w;
			seen++;
			vec3 p = uintBitsToFloat(a.xyz), v = p - P;
			float d2 = dot(v, v) / (r * r);
			if (d2 >= 1.0 || abs(dot(v, N)) > 0.4 * r || any(notEqual(ivec3(floor(p * map.y)), c)) || dot(CausticDir(b.z), N) < 0.5) continue;
			if (dot(CausticDir(b.y), N) <= 0.0) continue;
			sum += vec3(unpackHalf2x16(a.w), unpackHalf2x16(b.x).x) * (1.0 - d2);
			found++;
		}
		// A crowded cell: part of its photons stands for all
		E += sum * norm * float(CC[cell * 2u + 1u]) / float(max(seen, 1u));
	}
	return E * smoothstep(2.0, 8.0, float(found));
}
