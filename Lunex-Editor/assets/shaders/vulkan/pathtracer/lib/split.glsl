// Split tracer: records and queues between its passes
// A path between its first surface and the next: what the passes of the split tracer hand over
// Needs: transport.glsl (included before by the stage)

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
// Hit of a record whose bounce ends nobody knows where yet (or whose air is still to be counted). Less: that far, its air crossed
const float HIT_UNKNOWN = 1e7;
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
// What the air of its bounce leaves of a path
void crossedRec(uint at, vec3 T, float pdf, float t) {
	vec4 tp = min(vec4(ditherHalf(T), pdf), vec4(65000.0));
	PR[at].TP = uvec2(packHalf2x16(tp.xy), packHalf2x16(tp.zw));
	PR[at].Info = (PR[at].Info & ~0x3FFu) | (gDim & 0x3FFu);
	PR[at].Hit = t * 1.0001 + 1e-5;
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
// place it could have gone another way + 1, Hit light of the air on it (packLight). Those: O, D the other way, TP what it carries (halves), Hit probability, Path bits, Cones cone, Info next + 1
uint chainRecords() { return moreRecords() + uint(F.Adapt2.x); }
// A color in 32 bits: 8 for each channel, a common exponent of 5 (as the bits of a float: never a NaN nor a denormal)
float packLight(vec3 c) {
	c = min(c, vec3(65000.0));
	int e = clamp(int(floor(log2(max(max3(c), 1e-9)))) + 1, -14, 16);
	uvec3 m = uvec3(min(c * exp2(float(8 - e)) + 0.5, vec3(255.0)));
	return uintBitsToFloat((1u << 29) | (uint(e + 14) << 24) | (m.b << 16) | (m.g << 8) | m.r);
}
vec3 unpackLight(float f) {
	uint p = floatBitsToUint(f);
	return vec3(p & 255u, (p >> 8) & 255u, (p >> 16) & 255u) * exp2(float((p >> 24) & 31u) - 22.0);
}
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
const int WAVE_NEVER = 1000;   // (straight to the passes that follow it to its end)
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
