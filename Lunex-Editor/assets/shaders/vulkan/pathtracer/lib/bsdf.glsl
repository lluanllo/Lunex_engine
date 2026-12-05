// BSDF evaluation and sampling of the surfaces
// Needs: common.glsl (included before by the stage)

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
