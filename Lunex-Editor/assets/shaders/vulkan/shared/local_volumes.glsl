// Local volumes: boxes and spheres of medium (Volume components) and the puffs of particle systems in Volume
// mode. Each one's medium was baked into a brick of the atlas this frame (raster/volume/bake.comp): rgb the
// scattering per unit (color x density), a the extinction per unit (density). Shared by the raster and the
// path tracer, so both see the same smoke.
// The stage defines VOLUME_BUFFER_BINDING, VOLUME_ATLAS_BINDING (set 0) and int volumeCount() before including it
// (the bake defines VOLUME_WRITE: only the layout of a volume).

const int VOLUME_BRICK = 64, MAX_VOLUMES = 8;

struct LocalVolume {
	mat4 WorldToLocal;   // into the brick's [-1, 1] cube
	mat4 LocalToWorld;
	vec4 BoundsMin;      // world box around it; w shape: 0 box, 1 sphere, 2 particles
	vec4 BoundsMax;      // w edge softness
	vec4 Scatter;        // rgb color of the scattered light, w density
	vec4 Emission;       // rgb light given off per unit of density, w 1 = in the color of the particles
	vec4 Noise;          // xyz drift, w features per unit (0 = none)
	vec4 Params;         // x noise strength, y anisotropy, z seed
	ivec4 Particles;     // x first, y count (in VolParticle, two vec4 each)
};

#ifndef VOLUME_WRITE
layout(set = 0, binding = VOLUME_BUFFER_BINDING, std430) readonly buffer LocalVolumes {
	ivec4 VolHeader;
	uint VolMajorant[MAX_VOLUMES];   // (written by the bake; the path tracer reads its own copy)
	LocalVolume LV[MAX_VOLUMES];
	vec4 VolParticle[];              // position + radius, color + density
};
layout(set = 0, binding = VOLUME_ATLAS_BINDING) uniform sampler3D uVolumeAtlas;

// Where o + d t is inside volume i's box, within [0, tmax] (invD: 1 / d)
bool volumeSpan(int i, vec3 o, vec3 invD, float tmax, out float a, out float b) {
	vec3 t0 = (LV[i].BoundsMin.xyz - o) * invD, t1 = (LV[i].BoundsMax.xyz - o) * invD;
	vec3 lo = min(t0, t1), hi = max(t0, t1);
	a = max(max(lo.x, lo.y), max(lo.z, 0.0));
	b = min(min(hi.x, hi.y), min(hi.z, tmax));
	return a < b;
}
vec3 safeInverse(vec3 d) { return 1.0 / mix(d, vec3(1e-8), lessThan(abs(d), vec3(1e-8))); }

// Volume i at p: rgb scattering, a extinction (per unit)
vec4 volumeSample(int i, vec3 p) {
	vec3 q = (LV[i].WorldToLocal * vec4(p, 1.0)).xyz;
	if (max(abs(q.x), max(abs(q.y), abs(q.z))) >= 1.0) return vec4(0.0);
	const float n = float(VOLUME_BRICK);
	vec3 uvw = clamp(q * 0.5 + 0.5, 0.5 / n, 1.0 - 0.5 / n);   // (never into the next brick)
	uvw.z = (uvw.z + float(i)) / float(MAX_VOLUMES);
	return max(textureLod(uVolumeAtlas, uvw, 0.0), vec4(0.0));
}

// The local media at a point: extinction (gray), scattering (rgb), emission (radiance per unit), anisotropy
struct MediumPoint { float density; vec3 scatter; vec3 emission; float g; };

// The volumes in `mask` at p
MediumPoint volumesAt(vec3 p, uint mask) {
	MediumPoint m;
	m.density = 0.0; m.scatter = vec3(0.0); m.emission = vec3(0.0); m.g = 0.0;
	float gw = 0.0;
	for (int i = 0; i < MAX_VOLUMES; i++) {
		if ((mask & (1u << uint(i))) == 0u) continue;
		vec4 s = volumeSample(i, p);
		if (s.a <= 0.0) continue;
		m.density += s.a;
		m.scatter += s.rgb;
		m.emission += LV[i].Emission.rgb * (LV[i].Emission.w > 0.5 ? s.rgb : vec3(s.a));
		float w = s.r + s.g + s.b + 1e-6;
		m.g += w * LV[i].Params.y;
		gw += w;
	}
	m.g = gw > 0.0 ? m.g / gw : 0.0;
	return m;
}

// The volumes a ray crosses before tmax (a bit each) and where
uint volumeSpans(vec3 o, vec3 d, float tmax, out float a[MAX_VOLUMES], out float b[MAX_VOLUMES]) {
	uint mask = 0u;
	vec3 invD = safeInverse(d);
	for (int i = 0; i < MAX_VOLUMES; i++) {
		a[i] = 1e30; b[i] = 0.0;
		if (i < volumeCount() && volumeSpan(i, o, invD, tmax, a[i], b[i])) mask |= 1u << uint(i);
	}
	return mask;
}
#endif
