// Which punctual lights a point looks at: those that can reach it, from the lists that LightLists.cpp makes
// (cells of 4 x 4 x 4, cut again where many lights overlap; an entry: top bit = its children are there, else
// the first index of the list | how many << 20). Up to LIGHTS_LOOKED of them: a longer list gives its first
// ones (directional lights, then the strongest in the cell) and a few of the others, that stand for all of those
// Needs: common.glsl (included before by the stage)

layout(set = 0, binding = 29, std430) readonly buffer LightListB { uint LL[]; };   // corner of the box, entry of the outside, 1 / size, entry of the box, then all the rest
const int LIGHTS_LOOKED = 16, LIGHTS_ALWAYS = 12;   // (= kLightsLooked)

struct NearLights { int first; int count; int n; float u; };   // n: how many are looked at; first -1: the lights of the scene as they are

// u: which of the others of a longer list. The same number: the same lights
NearLights lightsNear(vec3 P, float u) {
	if (F.Counts.x <= LIGHTS_LOOKED) return NearLights(-1, F.Counts.x, F.Counts.x, u);
	vec3 p = (P - vec3(uintBitsToFloat(LL[0]), uintBitsToFloat(LL[1]), uintBitsToFloat(LL[2]))) * vec3(uintBitsToFloat(LL[4]), uintBitsToFloat(LL[5]), uintBitsToFloat(LL[6]));
	uint entry = LL[3];
	if (all(greaterThanEqual(p, vec3(0.0))) && all(lessThan(p, vec3(1.0)))) {
		entry = LL[7];
		for (int depth = 0; depth < 10 && (entry & 0x80000000u) != 0u; depth++) {
			p *= 4.0;
			uvec3 c = min(uvec3(p), uvec3(3u));
			p -= vec3(c);
			entry = LL[(entry & 0x7FFFFFFFu) + c.x + 4u * (c.y + 4u * c.z)];
		}
	}
	int count = int(entry >> 20);
	return NearLights(int(entry & 0xFFFFFu), count, min(count, LIGHTS_LOOKED), u);
}
// The k-th of them, and for how many lights it stands
int nearLight(NearLights l, int k, out float share) {
	share = 1.0;
	if (l.first < 0) return k;
	if (l.count > LIGHTS_LOOKED && k >= LIGHTS_ALWAYS) {
		share = float(l.count - LIGHTS_ALWAYS) / float(LIGHTS_LOOKED - LIGHTS_ALWAYS);
		k = min(LIGHTS_ALWAYS + int((float(k - LIGHTS_ALWAYS) + l.u) * share), l.count - 1);
	}
	return int(LL[l.first + k]);
}
// The number of a pixel in this frame, the same in all of its samples: the diffuse light without shadows
// (directLight) and what the shadows take from it (rt/direct.rgen) are of the same lights
float gSetU = 0.0;
void lightSet(ivec2 px) { gSetU = float(hashU(hashU(uint(px.x) + uint(px.y) * 65537u) + uint(F.Accum.x) * 0x9E3779B9u) >> 8) / 16777216.0; }
