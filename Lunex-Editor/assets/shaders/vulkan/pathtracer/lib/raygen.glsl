// Helpers of the ray generation stages: clamping, surfaces, accumulation
// Needs: lights.glsl (included before by the stage)

vec3 clampLuma(vec3 c, float m) { float l = max3(c); return m > 0.0 && l > m ? c * (m / l) : c; }
vec3 safe(vec3 c) { return any(isnan(c)) || any(isinf(c)) ? vec3(0.0) : max(c, vec3(0.0)); }

void cameraRay(vec2 pixel, vec4 lens, out vec3 o, out vec3 d) {
	vec2 ndc = pixel * F.Size.zw * 2.0 - 1.0;
	vec4 a = F.InvViewProj * vec4(ndc, -1.0, 1.0), b = F.InvViewProj * vec4(ndc, 1.0, 1.0);
	o = a.xyz / a.w;
	d = normalize(b.xyz / b.w - o);
	if (F.Accum.w != 0 && F.CamRight.w > 0.0) {
		// Thin lens: every ray meets its pinhole ray at the focal plane
		float cf = max(dot(d, F.CamForward.xyz), 1e-4);
		vec3 eye = F.CamPos.w > 0.5 ? o : F.CamPos.xyz;
		vec3 focus = eye + d * (F.CamUp.w / cf);
		vec2 p;
		int blades = int(F.CamForward.w);
		if (blades >= 3) {
			// Polygon aperture
			float n = float(blades), k = floor(lens.z * n), f = fract(lens.z * n);
			float r = sqrt(lens.w), a0 = 2.0 * PI * k / n, a1 = 2.0 * PI * (k + 1.0) / n;
			p = (vec2(cos(a0), sin(a0)) * (1.0 - f) + vec2(cos(a1), sin(a1)) * f) * r;
		}
		else { float r = sqrt(lens.z), th = 2.0 * PI * lens.w; p = r * vec2(cos(th), sin(th)); }
		p *= F.CamRight.w;
		vec3 shift = F.CamRight.xyz * p.x + F.CamUp.xyz * p.y;
		float nearT = distance(o, eye);
		d = normalize(focus - (eye + shift));
		o = eye + shift + d * nearT;
	}
}

// Between voxels by chance: no visible blocks
vec3 cacheJitter(vec3 P, vec3 N) {
	int level;
	float size = cacheVoxel(P, level);
	vec3 t, b;
	basis(N, t, b);
	uint h = hashCombine(gPixelSeed, gIndex * 5557u + gDim);
	h = hashU(h); float x = float(h >> 8) / 16777216.0 - 0.5;
	h = hashU(h + 1u); float y = float(h >> 8) / 16777216.0 - 0.5;
	return P + (t * x + b * y) * size;
}
bool gCached;          // the ray ended in the cache...
vec3 gCachedL;         // ...with this light
float gCachedT;
#ifndef NO_TRACE
float gTMax = 1e7;       // of the next trace, when where it ends is already known
void traceIt(vec3 o, vec3 d, uint kind, float cone, float spread, bool first, bool useCache) {
	gCached = false;
	COUNT(cRadiance);
	payload.t = -1.0;
	payload.bary = gPx.x | (gPx.y << 16);
	payload.d[0] = kind;
	payload.d[1] = floatBitsToUint(cone);
	payload.d[2] = floatBitsToUint(spread);
	payload.d[3] = hashCombine(gPixelSeed, gIndex * 131u + gDim);
#ifdef REORDER
	if (first) { traceRayEXT(uScene, gl_RayFlagsNoneEXT, MASK_RADIANCE, 0, 2, 0, o, 0.0, d, 1e7, 0); return; }
	hitObjectNV ho;
	hitObjectTraceRayNV(ho, uScene, gl_RayFlagsNoneEXT, MASK_RADIANCE, 0, 2, 0, o, 0.0, d, gTMax, 0);
	if (useCache && (F.Quality.z & FLAG_SKIP_SHADING) != 0 && hitObjectIsHitNV(ho)) {
		// The surface does not even need its material when the cache knows what leaves it
		Instance ins = I[hitObjectGetInstanceCustomIndexNV(ho)];
		float t = hitObjectGetRayTMaxNV(ho);
		int level;
		if (mod(ins.Pad, 2.0) < 0.5 && t > cacheVoxel(o, level)) {
			vec3 p0, p1, p2;
			emissiveTriangle(ins, hitObjectGetPrimitiveIndexNV(ho), p0, p1, p2);
			vec3 n = normalize(cross(p1 - p0, p2 - p0));
			if (dot(n, d) > 0.0) n = -n;
			vec3 P = o + d * t;
			if (cacheGet(cacheJitter(P, n), n, gCachedL)) { gCached = true; gCachedT = t; payload.t = t; COUNT(cSaved); return; }
		}
	}
	reorderThreadNV(ho);
	hitObjectExecuteShaderNV(ho, 0);
#else
	traceRayEXT(uScene, gl_RayFlagsNoneEXT, MASK_RADIANCE, 0, 2, 0, o, 0.0, d, gTMax, 0);
#endif
	gTMax = 1e7;
}
void trace(vec3 o, vec3 d, uint kind, float cone, float spread, bool first, bool useCache) {
#ifdef PT_CLOCK
	uint t0 = TNOW();
	payload.d[26] = 0u;
	traceIt(o, d, kind, cone, spread, first, useCache);
	gTk[1] += TNOW() - t0;
	gTk[13]++;
	if (gCached) gTk[14]++;
	gTk[2] += payload.d[26];
#else
	traceIt(o, d, kind, cone, spread, first, useCache);
#endif
}
#endif

