// Participating media: the inside of volumetric objects (homogeneous) and the air of the world
// (World Volume: full density below a height, thinning exponentially above it, up to a distance).
// The air is integrated in closed form: its transmittance has no noise and the distance where a path
// scatters is sampled exactly (no null collisions)
// Needs: common.glsl, bsdf.glsl, lights.glsl (included before by the stage)

// ---- Phase (Henyey-Greenstein) ----
// Share of the light that turns by acos(c) (c = 1 keeps going forward)
float hgPhase(float c, float g) {
	float g2 = g * g;
	return (1.0 - g2) / (4.0 * PI * pow(max(1.0 + g2 - 2.0 * g * c, 1e-4), 1.5));
}
// A new direction around d with probability hgPhase
vec3 hgSample(vec3 d, float g, vec2 u) {
	float c;
	if (abs(g) < 1e-3) c = 1.0 - 2.0 * u.x;
	else { float q = (1.0 - g * g) / (1.0 - g + 2.0 * g * u.x); c = (1.0 + g * g - q * q) / (2.0 * g); }
	vec3 t, b;
	basis(d, t, b);
	float s = sqrt(max(1.0 - c * c, 0.0)), a = 2.0 * PI * u.y;
	return normalize(t * (s * cos(a)) + b * (s * sin(a)) + d * c);
}

#include "gas.glsl"

// Emission `e` per unit of density gathered over `depth` (density integrated along the segment),
// dimmed by the medium between each point and the start of the segment
vec3 mediumGlow(vec3 e, vec3 sigmaT, float depth) {
	vec3 x = sigmaT * depth;
	return e * mix((1.0 - exp(-x)) / max(sigmaT, vec3(1e-8)), vec3(depth), lessThan(x, vec3(1e-4)));
}

// ---- Air of the world ----
bool airOn() { return F.VolAbsorb.w > 0.5; }
float airReach() { return F.VolEmission.w; }
float airDensity(vec3 p) { return min(exp(-F.VolHeight.y * (p.y - F.VolHeight.x)), 1.0); }

// Density integrated over [a, b] of a piece of ray that stays on one side of the height
// (y0: height of the origin over it, dy: vertical part of the direction)
float airPiece(float y0, float dy, float a, float b) {
	float len = b - a;
	if (len <= 0.0) return 0.0;
	float ya = y0 + dy * a;
	if (ya + dy * len * 0.5 <= 0.0) return len;
	float rho = exp(-F.VolHeight.y * max(ya, 0.0)), kd = F.VolHeight.y * dy;
	return rho * (abs(kd * len) < 1e-4 ? len * (1.0 - 0.5 * kd * len) : (1.0 - exp(-kd * len)) / kd);
}
// Where the ray crosses the height (< 0: it does not ahead of the origin)
float airCrossing(float y0, float dy) { return abs(dy) > 1e-6 ? -y0 / dy : -1.0; }

// Density integrated along the ray from o to o + d t
float airDepth(vec3 o, vec3 d, float t) {
	float y0 = o.y - F.VolHeight.x, tc = airCrossing(y0, d.y);
	if (tc > 0.0 && tc < t) return airPiece(y0, d.y, 0.0, tc) + airPiece(y0, d.y, tc, t);
	return airPiece(y0, d.y, 0.0, t);
}

// The distance at which the density integrated from o reaches `depth` (1e30: never, the air thins out first)
float airDistance(vec3 o, vec3 d, float depth) {
	float y0 = o.y - F.VolHeight.x, dy = d.y, k = F.VolHeight.y, tc = airCrossing(y0, dy);
	float a = 0.0;
	for (int piece = 0; piece < 2; piece++) {
		float b = piece == 0 && tc > 0.0 ? tc : 1e30;
		float ya = y0 + dy * a;
		// (past the crossing the direction says the side: at it the height is 0 give or take rounding)
		bool below = b < 1e29 ? ya + dy * (b - a) * 0.5 <= 0.0 : piece == 1 ? dy < 0.0 : (ya < 0.0 || (ya == 0.0 && dy <= 0.0));
		if (below) {
			if (a + depth <= b) return a + depth;
			depth -= b - a;
		}
		else {
			float rho = exp(-k * max(ya, 0.0)), kd = k * dy;
			if (abs(kd) < 1e-7) {
				if (a + depth / rho <= b) return a + depth / rho;
				depth -= (b - a) * rho;
			}
			else {
				float x = depth * kd / rho;   // 1 - exp(-kd s)
				if (x < 1.0) {
					float s = -log(1.0 - x) / kd;
					if (a + s <= b) return a + s;
				}
				if (b > 1e29) return 1e30;
				depth -= airPiece(y0, dy, a, b);
			}
		}
		a = b;
		if (a > 1e29) break;
	}
	return 1e30;
}

// A density depth inside a segment of `depthSeg` with probability sigma exp(-sigma x) (uniform when clear)
float airSampleDepth(float sigma, float depthSeg, float u) {
	if (sigma * depthSeg < 1e-5) return u * depthSeg;
	return -log(max(1.0 - u * (1.0 - exp(-sigma * depthSeg)), 1e-7)) / sigma;
}
// Its probability for each channel (tr = exp(-sigmaT x), trSeg = exp(-sigmaT depthSeg))
vec3 airDepthPdf(vec3 sigmaT, vec3 tr, vec3 trSeg, float depthSeg) {
	return mix(sigmaT * tr / max(1.0 - trSeg, vec3(1e-8)), vec3(1.0 / max(depthSeg, 1e-8)), lessThan(sigmaT * depthSeg, vec3(1e-5)));
}

// A path that goes on over a segment of length t: whether it turns in the air before its end, and where. T takes
// what getting there, or through, is worth
bool airTurns(vec3 o, vec3 d, float t, vec4 u, inout vec3 T, out float dist) {
	vec3 sigmaS = F.VolScatter.rgb, sigmaT = sigmaS + F.VolAbsorb.rgb;
	float seg = min(t, airReach()), depthSeg = airDepth(o, d, seg);
	int ch = min(int(u.x * 3.0), 2);
	float depth = sigmaT[ch] > 1e-8 ? -log(max(1.0 - u.y, 1e-7)) / sigmaT[ch] : 1e30;
	dist = 1e30;
	if (depth < depthSeg) {
		dist = min(airDistance(o, d, depth), seg * 0.9999);   // inside the segment (rounding near the end of the air)
		vec3 tr = exp(-sigmaT * depth);
		T *= sigmaS * tr / max((sigmaT.r * tr.r + sigmaT.g * tr.g + sigmaT.b * tr.b) / 3.0, 1e-8);
		return true;
	}
	vec3 trSeg = exp(-sigmaT * depthSeg);
	T *= trSeg / max((trSeg.r + trSeg.g + trSeg.b) / 3.0, 1e-8);
	return false;
}
// The same for the split passes, that know nothing but surfaces, with the local volumes. False: the path is for the
// loop (rt/split_path.rgen), that decides the same again (the numbers are the same) and goes on from there
bool mediaOn() { return airOn() || volumesOn(); }
bool crossingOn() { return mediaOn() || gasOn(); }
bool airCrossed(vec3 o, vec3 d, float t, inout vec3 T) {
	if (volumesOn()) {
		float tc;
		MediumPoint mp;
		vec3 glow = vec3(0.0);
		if (volumeCollide(o, d, t, tc, mp, glow) || max3(glow) > 0.0) return false;
	}
	if (!airOn()) return true;
	float dist;
	return max3(F.VolEmission.rgb) <= 0.0 && !airTurns(o, d, t, rnd4(), T, dist);
}

// ---- Light scattered toward the path at p (one punctual light, its shadow and the phase) ----
#ifndef NO_TRACE
vec3 mediumLight(vec3 p, vec3 d, float g) {
	if (F.Counts.x <= 0) return vec3(0.0);
	// Chosen by what it gives here (as the surfaces do: one of many lights at random would leave the halo of
	// each to a few samples so bright that the limit of fireflies takes them away)
	vec4 ul = rnd4();
	NearLights near = lightsNear(p, ul.w);
	float sum = 0.0, chosenW = 0.0, chosenShare = 1.0, x = ul.x;
	int chosen = -1;
	vec3 ld, Li;
	float ldist, share;
	for (int k = 0; k < near.n; k++) {
		int i = nearLight(near, k, share);
		Li = lightAt(i, p, ld, ldist) * share;
		float w = luma(Li) * hgPhase(dot(d, ld), g);
		if (w <= 0.0) continue;
		sum += w;
		float q = w / sum;
		if (x < q) { chosen = i; chosenW = w; chosenShare = share; x /= q; }
		else x = (x - q) / max(1.0 - q, 1e-6);
	}
	if (chosen < 0) return vec3(0.0);
	Li = lightAt(chosen, p, ld, ldist);
	softenLight(L[chosen], p, ul.yz, ld, ldist);
	// (a light without shadows lights the air through what is around it too, as it does the surfaces)
	vec3 vis = L[chosen].Cone.w > 0.5 ? vec3(1.0) : visibility(p, ld, ld, ldist);
	return Li * vis * (hgPhase(dot(d, ld), g) * sum / chosenW * chosenShare);
}

// What the air scatters toward o along a segment that keeps going (its surface is seen through the air): one point
// of it, a light and the sky. seg, depthSeg, trSeg: length of the segment inside the air, density, transmittance
vec3 airScatter(vec3 o, vec3 d, float seg, float depthSeg, vec3 trSeg, vec4 u) {
	float g = F.VolScatter.w;
	vec3 sigmaS = F.VolScatter.rgb, sigmaT = sigmaS + F.VolAbsorb.rgb;
	float depth = airSampleDepth(sigmaT[min(int(u.x * 3.0), 2)], depthSeg, u.y);
	vec3 p = o + d * min(airDistance(o, d, depth), seg);   // (rounding near the end of the air: the end)
	vec3 tr = exp(-sigmaT * depth);
	vec3 pdf = airDepthPdf(sigmaT, tr, trSeg, depthSeg);
	vec3 w = sigmaS * tr / max((pdf.r + pdf.g + pdf.b) / 3.0, 1e-8);   // (the density cancels)
	vec3 sd = hgSample(d, g, u.zw);
	vec3 sky = envSeen(sd, 0.0) * F.EnvDist.w * visibility(p, sd, sd, 1e6);   // (phase over its own pdf: 1)
	return w * (mediumLight(p, d, g) + sky);
}

// All of the air of a segment of length t: what it adds; T is what gets through it
vec3 airSegment(vec3 o, vec3 d, float t, inout vec3 T) {
	vec3 sigmaS = F.VolScatter.rgb, sigmaT = sigmaS + F.VolAbsorb.rgb;
	float seg = min(t, airReach()), depthSeg = airDepth(o, d, seg);
	if (depthSeg <= 0.0) return vec3(0.0);
	vec3 trSeg = exp(-sigmaT * depthSeg), glow = T * mediumGlow(F.VolEmission.rgb, sigmaT, depthSeg);
	if (max3(sigmaS) > 0.0) glow += clampLuma(safe(T * airScatter(o, d, seg, depthSeg, trSeg, rnd4())), F.Params.x);
	T *= trSeg;
	return glow;
}

// The local volumes between the camera and the first surface, marched: what they add, and T, what gets through.
// Few steps are enough (their media are smooth); their light, the dear part, is estimated at two of the points.
// `mean`: share of the light of the air behind and among them that gets out
vec3 volumeSegment(vec3 o, vec3 d, float t, out float T, out float mean) {
	const int STEPS = 24, POINTS = 2;
	T = 1.0;
	mean = 1.0;
	float a[MAX_VOLUMES], b[MAX_VOLUMES];
	uint mask = volumeSpans(o, d, t, a, b);
	if (mask == 0u) return vec3(0.0);
	float inside = 0.0;
	for (int i = 0; i < MAX_VOLUMES; i++) if ((mask & (1u << uint(i))) != 0u) inside += b[i] - a[i];
	float dt = inside / float(STEPS), at = 0.0, start = rnd4().x, seen = 0.0, reach = min(t, airReach()), last = 0.0;
	bool entered = false;
	vec3 glow = vec3(0.0);
	float sum[POINTS], where[POINTS], turn[POINTS], pale[POINTS];
	vec3 worth[POINTS];
	vec4 u = rnd4();
	for (int k = 0; k < POINTS; k++) { sum[k] = 0.0; where[k] = -1.0; turn[k] = 0.0; pale[k] = 0.0; worth[k] = vec3(0.0); }
	for (int k = 0; k < STEPS + MAX_VOLUMES; k++) {
		float next;
		float mu = spanMajorant(mask, a, b, at, next);
		if (next > 1e29) break;
		if (mu <= 0.0) { at = next; entered = false; continue; }
		if (!entered) { at += dt * start; entered = true; }   // (the points of a volume start at random: no layers)
		if (at >= next) { at = next; entered = false; continue; }
		MediumPoint m = volumesAt(o + d * at, mask);
		float through = exp(-m.density * dt), taken = m.density > 1e-6 ? (1.0 - through) / m.density : dt;
		glow += T * m.emission * taken;
		vec3 w = T * m.scatter * taken;
		float lw = luma(w);
		if (lw > 0.0) for (int p = 0; p < POINTS; p++) {
			sum[p] += lw;
			float q = lw / sum[p], x = p == 0 ? u.x : u.y;
			if (x < q) { where[p] = at; turn[p] = m.g; pale[p] = luma(m.scatter) / max(m.density, 1e-6); worth[p] = w / lw; x /= q; }
			else x = (x - q) / max(1.0 - q, 1e-6);
			if (p == 0) u.x = x; else u.y = x;
		}
		seen += T * (min(at, reach) - min(last, reach));
		last = at;
		T *= through;
		if (T < 0.004) { T = 0.0; break; }
		at += dt;
	}
	mean = clamp((seen + T * max(reach - last, 0.0)) / max(reach, 1e-4), 0.0, 1.0);
	for (int k = 0; k < POINTS; k++) {
		if (where[k] < 0.0) continue;
		vec3 p = o + d * where[k], sd = hgSample(d, turn[k], rnd4().xy);
		gSmokeAlbedo = min(pale[k], 1.0);
		vec3 sky = envSeen(sd, 0.0) * F.EnvDist.w * visibility(p, sd, sd, 1e6);
		glow += clampLuma(safe(worth[k] * (sum[k] / float(POINTS)) * (mediumLight(p, d, turn[k]) + sky)), F.Params.x);
		gSmokeAlbedo = 0.0;
	}
	return glow;
}
#endif
