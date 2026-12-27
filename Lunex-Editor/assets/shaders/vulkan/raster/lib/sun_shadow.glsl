// Sun shadow: cascades in one atlas (tile c at (c % 2, c / 2)), near ones small and sharp, far ones
// large. Penumbrae as wide as the sun's disc makes them (PCSS): a search for what blocks the light,
// then a filter whose size grows with the distance from the blocker to the surface.
// Needs: frame.glsl (F.SunCascades, F.CascadeFar / Texel / Depth, F.ShadowParams, uShadow, uShadowDepth)

const int kSunBlockerTaps = 12;
const int kSunFilterTaps = 16;
const float kSunMaxPenumbraTexels = 24.0;
const float kSunMaxBlockerDistance = 12.0;   // world: farther blockers than this barely widen the search

// Per pixel value in [0, 1) (interleaved gradient noise): rotates the filters, picks between cascades
float SunShadowNoise() { return fract(52.9829189 * fract(dot(PIXEL_POS, vec2(0.06711056, 0.00583715)))); }

// Cascade that holds p (-1: beyond the last one). In the last tenth of each the next one takes over for
// the pixels whose `dither` is below how far in the band p is: no seam between them
int SunCascadeOf(vec3 p, float dither) {
	int count = int(F.ShadowParams.x + 0.5);
	float d = -(F.View * vec4(p, 1.0)).z;
	for (int i = 0; i < count; i++) {
		float far = F.CascadeFar[i];
		if (d >= far) continue;
		float band = 0.1 * (far - (i > 0 ? F.CascadeFar[i - 1] : 0.0));
		if (i + 1 < count && dither < (d - (far - band)) / band) return i + 1;
		return i;
	}
	return -1;
}

// Where p falls in cascade c (uv of its tile, depth 0..1); false outside it
bool SunCascadeCoord(int c, vec3 p, out vec2 uv, out float depth) {
	vec4 lp = F.SunCascades[c] * vec4(p, 1.0);
	vec3 s = lp.xyz / lp.w;
	uv = s.xy * 0.5 + 0.5;
	depth = s.z * 0.5 + 0.5;
	return all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))) && depth < 1.0;
}

// Atlas uv of a tile uv, kept a texel inside the tile: filters never read the neighbour cascade
vec2 SunAtlasUV(int c, vec2 uv) {
	float margin = 2.0 * F.ShadowParams.y;
	return (clamp(uv, vec2(margin), vec2(1.0 - margin)) + vec2(c & 1, c >> 1)) * 0.5;
}

// Point i of n spread evenly over the unit disc, turned by phi
vec2 SunVogelDisk(int i, int n, float phi) {
	float r = sqrt((float(i) + 0.5) / float(n));
	float th = float(i) * 2.39996323 + phi;
	return r * vec2(cos(th), sin(th));
}

// Fades the shadow out at the end of the last cascade
float SunShadowReach(vec3 p, int c) {
	int last = int(F.ShadowParams.x + 0.5) - 1;
	if (c != last) return 1.0;
	float far = F.CascadeFar[last];
	if (far > 1e29) return 1.0;   // orthographic view: one cascade, no end
	float d = -(F.View * vec4(p, 1.0)).z;
	return 1.0 - smoothstep(0.85 * far, far, d);
}

// Sun light reaching P (on a face of normal N: not the smoothed one; Ld towards the sun): 1 lit, 0 in shadow
float SunShadow(vec3 P, vec3 N, vec3 Ld) {
	float noise = SunShadowNoise();
	int c = SunCascadeOf(P, noise);
	if (c < 0) return 1.0;
	float texelWorld = F.CascadeTexel[c];
	float depthWorld = F.CascadeDepth[c];
	float NdotL = clamp(dot(N, Ld), 0.0, 1.0);
	// Normal offset against acne: a texel and a half, more where the light grazes the surface
	vec3 p = P + N * texelWorld * (1.5 - NdotL);
	vec2 uv; float depth;
	if (!SunCascadeCoord(c, p, uv, depth)) return 1.0;
	float tileTexel = 2.0 * F.ShadowParams.y;            // a texel in tile uv
	float sunRadius = F.ShadowParams.w;                  // tan of the sun's angular radius
	float slope = min(sqrt(max(1.0 - NdotL * NdotL, 0.0)) / max(NdotL, 0.05), 8.0);   // tan of the light's angle
	float phi = noise * 6.2831853;

	// ---- What blocks the light, on average (depths in world units from the light) ----
	float receiver = depth * depthWorld;
	float searchTexels = clamp(sunRadius * kSunMaxBlockerDistance / texelWorld, 2.0, kSunMaxPenumbraTexels);
	float blockers = 0.0, blockerSum = 0.0;
	for (int i = 0; i < kSunBlockerTaps; i++) {
		vec2 o = SunVogelDisk(i, kSunBlockerTaps, phi) * searchTexels;
		float d = textureLod(uShadowDepth, SunAtlasUV(c, uv + o * tileTexel), 0.0).r * depthWorld;
		// The surface itself, tilted across the search disc, is not a blocker
		if (d < receiver - texelWorld * (1.0 + length(o) * slope)) { blockers += 1.0; blockerSum += d; }
	}
	if (blockers == 0.0) return 1.0;
	float blocker = blockerSum / blockers;

	// ---- Penumbra: the sun's disc seen from the surface, over the gap to the blocker ----
	float radiusTexels = clamp((receiver - blocker) * sunRadius / texelWorld, 1.0, kSunMaxPenumbraTexels);
	float lit = 0.0;
	for (int i = 0; i < kSunFilterTaps; i++) {
		vec2 o = SunVogelDisk(i, kSunFilterTaps, phi) * radiusTexels;
		float bias = texelWorld * length(o) * slope / depthWorld;
		lit += texture(uShadow, vec3(SunAtlasUV(c, uv + o * tileTexel), depth - bias));
	}
	lit /= float(kSunFilterTaps);
	lit = mix(1.0, lit, SunShadowReach(P, c));
	return mix(1.0, lit, F.ShadowParams.z);
}

// Sun shadow of a point in the air (volumes): one comparison, the many samples per pixel filter it
float SunShadowTap(vec3 p) {
	int c = SunCascadeOf(p, 1.0);
	vec2 uv; float depth;
	if (c < 0 || !SunCascadeCoord(c, p, uv, depth)) return 1.0;
	float lit = mix(1.0, texture(uShadow, vec3(SunAtlasUV(c, uv), depth)), SunShadowReach(p, c));
	return mix(1.0, lit, F.ShadowParams.z);
}
