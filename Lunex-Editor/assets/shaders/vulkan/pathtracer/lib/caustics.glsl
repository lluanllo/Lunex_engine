// Photon lookup for caustics
// Photons of the frame: lists in a hash grid. The light that reaches a rough surface through glass or
// off polished metal belongs to them; everything else to the paths, so nothing is counted twice
// Needs: common.glsl (included before by the stage)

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
bool isCaster(int inst) { return mod(I[inst].Pad, 4.0) > 1.5; }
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
