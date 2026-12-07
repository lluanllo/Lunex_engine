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

// ---- Light scattered toward the path at p (one punctual light, its shadow and the phase) ----
#ifndef NO_TRACE
vec3 mediumLight(vec3 p, vec3 d, float g) {
	if (F.Counts.x <= 0) return vec3(0.0);
	vec4 ul = rnd4();
	int li = min(int(ul.x * float(F.Counts.x)), F.Counts.x - 1);
	vec3 ld; float ldist;
	vec3 Li = punctualLight(L[li], p, ld, ldist);
	if (max3(Li) <= 0.0) return vec3(0.0);
	softenLight(L[li], p, ul.yz, ld, ldist);
	return Li * visibility(p, ld, ld, ldist) * (hgPhase(dot(d, ld), g) * float(F.Counts.x));
}
#endif
