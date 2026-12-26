// Local volumes in the path tracer (shared/local_volumes.glsl: the same baked media the raster marches).
// Their density varies, so distances are sampled against a majorant (the densest voxel of each volume,
// summed over the volumes a piece of the ray is inside):
//  - volumeCollide: delta tracking, the first point where the media scatter or absorb (and their glow on the way)
//  - volumeTransmit: ratio tracking, how much of the light gets through (shadow rays, the first segment)
// Needs: common.glsl, bsdf.glsl (rnd4)

#define VOLUME_BUFFER_BINDING 27
#define VOLUME_ATLAS_BINDING 28
int volumeCount() { return int(F.VolHeight.z + 0.5); }
#include "../../shared/local_volumes.glsl"

bool volumesOn() { return F.VolHeight.z > 0.5; }
float volumeMajorant(int i) { return uintBitsToFloat(VolMajorant[i]); }

// The majorant at t (the volumes whose span holds it) and where the next span starts or ends
float spanMajorant(uint mask, float a[MAX_VOLUMES], float b[MAX_VOLUMES], float t, out float next) {
	float mu = 0.0;
	next = 1e30;
	for (int i = 0; i < MAX_VOLUMES; i++) {
		if ((mask & (1u << uint(i))) == 0u) continue;
		if (t >= a[i] && t < b[i]) { mu += volumeMajorant(i); next = min(next, b[i]); }
		else if (a[i] > t) next = min(next, a[i]);
	}
	return mu;
}

// The first point before tmax where the local media scatter or absorb the path (false: it gets through);
// their emission on the way is added to `glow` (one estimate per tentative point: emission / majorant)
bool volumeCollide(vec3 o, vec3 d, float tmax, out float tc, out MediumPoint mp, inout vec3 glow) {
	tc = tmax;
	mp.density = 0.0; mp.scatter = vec3(0.0); mp.emission = vec3(0.0); mp.g = 0.0;
	float a[MAX_VOLUMES], b[MAX_VOLUMES];
	uint mask = volumeSpans(o, d, tmax, a, b);
	if (mask == 0u) return false;
	float t = 0.0;
	for (int k = 0; k < 256; k++) {
		float next;
		float mu = spanMajorant(mask, a, b, t, next);
		if (next > 1e29) return false;   // past every volume
		if (mu <= 0.0) { t = next; continue; }
		vec4 u = rnd4();
		float step = -log(max(1.0 - u.x, 1e-7)) / mu;
		if (t + step >= next) { t = next; continue; }   // (memoryless: start again at the boundary)
		t += step;
		mp = volumesAt(o + d * t, mask);
		glow += mp.emission / mu;
		if (u.y * mu < mp.density) { tc = t; return true; }
	}
	return false;
}

// Share of the light that crosses the local media from o to o + d tmax (an unbiased estimate); their
// emission on the way, dimmed by what is in front of it, is added to `glow`
float volumeTransmit(vec3 o, vec3 d, float tmax, inout vec3 glow) {
	float a[MAX_VOLUMES], b[MAX_VOLUMES];
	uint mask = volumeSpans(o, d, tmax, a, b);
	if (mask == 0u) return 1.0;
	float t = 0.0, tr = 1.0;
	for (int k = 0; k < 256; k++) {
		float next;
		float mu = spanMajorant(mask, a, b, t, next);
		if (next > 1e29) break;
		if (mu <= 0.0) { t = next; continue; }
		float step = -log(max(1.0 - rnd4().x, 1e-7)) / mu;
		if (t + step >= next) { t = next; continue; }
		t += step;
		MediumPoint m = volumesAt(o + d * t, mask);
		glow += tr * m.emission / mu;
		tr *= 1.0 - min(m.density / mu, 1.0);
		// Almost nothing left: Russian roulette keeps the estimate unbiased
		if (tr < 0.05) { if (rnd4().x > tr * 10.0) return 0.0; tr = 0.1; }
	}
	return tr;
}
// The same marched: hardly any noise and a little blurred, for the images that have no time to converge
// (gSmokeAlbedo > 0: toward a point inside pale smoke, where much of the light arrives after turning several times.
// The curve was fitted by eye to converged images)
float gSmokeAlbedo = 0.0;
float volumeMarch(vec3 o, vec3 d, float tmax) {
	const int STEPS = 8;
	float a[MAX_VOLUMES], b[MAX_VOLUMES], start = rnd4().x, depth = 0.0;
	uint mask = volumeSpans(o, d, tmax, a, b);
	for (int i = 0; i < MAX_VOLUMES; i++) {
		if ((mask & (1u << uint(i))) == 0u || volumeMajorant(i) <= 0.0) continue;
		float dt = (b[i] - a[i]) / float(STEPS);
		for (int k = 0; k < STEPS && depth < 12.0; k++) depth += volumeSample(i, o + d * (a[i] + (float(k) + start) * dt)).a * dt;
	}
	float straight = exp(-depth);
	return straight + 2.3 * gSmokeAlbedo * gSmokeAlbedo * (1.0 - straight) * exp(-depth * 0.35);
}
float volumeTransmit(vec3 o, vec3 d, float tmax) {
	if (F.Accum.z == 0) return volumeMarch(o, d, tmax);
	vec3 glow = vec3(0.0);
	return volumeTransmit(o, d, tmax, glow);
}
