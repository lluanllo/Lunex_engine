// Lights: shadow rays, light selection and sampling, sky
// Needs: common.glsl, bsdf.glsl (included before by the stage)

#include "volumes.glsl"
#include "light_lists.glsl"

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
		if (!colored) return volumesOn() ? vec3(volumeTransmit(o, d, tmax)) : vec3(1.0);
	}
#endif
	traceRayEXT(uScene, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsSkipClosestHitShaderEXT, MASK_SHADOW, 1, 2, 1, o, 0.0, d, tmax, 1);
#ifdef PT_CLOCK
	gTk[4] += shadow.ticks;
#endif
	if (shadow.hit != 0) return vec3(0.0);
	// Smoke and clouds in the way dim it too
	return volumesOn() ? shadow.T * volumeTransmit(o, d, tmax) : shadow.T;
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
// The same of light i of the scene: clouds and smoke dim the sun
vec3 lightAt(int i, vec3 P, out vec3 d, out float dist) { vec3 Li = punctualLight(L[i], P, d, dist); return Li * cloudShadow(i, P) * SmokeShadow(i, P); }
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
// Diffuse part of evalBsdf alone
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
		// One light of those that can reach it, chosen by what it gives here
		NearLights near = lightsNear(s.P, gApart ? gSetU : float(hashU(hashCombine(gPixelSeed, gIndex * 977u + gDim)) >> 8) / 16777216.0);
		float sum = 0.0, chosenW = 0.0, chosenShare = 1.0, x = u.x;
		int chosen = -1;
		Rough rough_ = roughOf(s);
		for (int k = 0; k < near.n; k++) {
			vec3 d;
			float dist, share;
			int i = nearLight(near, k, share);
			vec3 Li = lightAt(i, s.P, d, dist) * share;
			if (max3(Li) <= 0.0) continue;
			if (gApart) gUnshadowed += evalDiffuse(s, d) * Li;
			float w = roughWeight(rough_, s, d, !gApart) * luma(Li);
			if (w <= 0.0) continue;
			sum += w;
			// Reservoir
			float p = w / sum;
			if (x < p) { chosen = i; chosenW = w; chosenShare = share; x /= p; }
			else x = (x - p) / max(1.0 - p, 1e-6);
		}
		if (chosen >= 0) {
			Light l = L[chosen];
			vec3 d, ds;
			float dist, distS;
			vec3 Li = lightAt(chosen, s.P, d, dist);
			ds = d; distS = dist;
			softenLight(l, s.P, u.yz, ds, distS);
			Eval e = evalBsdf(s, d, true);
			if (gFocusing) e.spec = vec3(0.0);
			if (gApart) e.diff = vec3(0.0);
			vec3 k = Li * (sum / chosenW * chosenShare * scale);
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
			vec3 c = envSeen(d, 0.0);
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
