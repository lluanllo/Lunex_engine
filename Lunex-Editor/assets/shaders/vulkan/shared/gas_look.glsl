// How the gas of a domain looks: where it thins out, the light it stops and the light it gives off
// Needs: D, the domain (raster/gas/gas_common.glsl; the path tracer has some of it, pathtracer/lib/gas.glsl)

float Hash(ivec3 p) {
	uint h = uint(p.x) * 374761393u + uint(p.y) * 668265263u + uint(p.z) * 2147483647u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return float((h ^ (h >> 16)) & 0xFFFFu) / 65535.0;
}
float Noise(vec3 p) {
	ivec3 i = ivec3(floor(p));
	vec3 f = p - vec3(i);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(Hash(i), Hash(i + ivec3(1, 0, 0)), f.x), mix(Hash(i + ivec3(0, 1, 0)), Hash(i + ivec3(1, 1, 0)), f.x), f.y),
		mix(mix(Hash(i + ivec3(0, 0, 1)), Hash(i + ivec3(1, 0, 1)), f.x), mix(Hash(i + ivec3(0, 1, 1)), Hash(i + ivec3(1, 1, 1)), f.x), f.y), f.z);
}

// Share of the gas that is seen at g (cells): it thins out, unevenly, before an open side, so that the end of the box does not show
float Fade(vec3 g) {
	float fade = 1.0, uneven = -1.0;
	for (int a = 0; a < 3; a++) {
		float width = max(float(D.Size[a]) * 0.18, 2.0), to = 1e9;
		if ((D.Counts.z & (1 << (2 * a))) != 0) to = g[a];
		if ((D.Counts.z & (2 << (2 * a))) != 0) to = min(to, float(D.Size[a]) - g[a]);
		if (to >= width) continue;
		if (uneven < 0.0) uneven = Noise(g * 0.22 + D.Step.w) * 0.6 + Noise(g * 0.5) * 0.2;
		fade *= smoothstep(uneven * 0.7, 1.0, to / width);
	}
	return fade;
}

// Light a body at `kelvin` gives off at three wavelengths (610, 549, 468 nm)
vec3 Planck(float kelvin) {
	const vec3 c = 14387.77 / vec3(0.610, 0.549, 0.468);
	const vec3 w = vec3(1.0, 1.694, 3.762);   // (610 / wavelength)^5
	return w / (exp(min(c / max(kelvin, 200.0), vec3(80.0))) - 1.0);
}
// The light of a thick flame at temperature x (1 = the flame's): the color of a black body that cools, and the fourth
// power of the temperature (as the eye sees a fire: the light at one wavelength falls much faster)
vec3 Glow(float x) {
	if (D.Lists.z > 0) {   // (its own colors: brighter as it is hotter)
		vec3 own = D.Ramp[0].rgb;
		for (int i = 1; i < D.Lists.z; i++) own = mix(own, D.Ramp[i].rgb, clamp((x - D.Ramp[i - 1].w) / max(D.Ramp[i].w - D.Ramp[i - 1].w, 1e-3), 0.0, 1.0));
		return own * own * (min(x, 1.8) * min(x, 1.8)) * D.Fire.rgb * D.Fire.w * 1.6;
	}
	vec3 c = Planck(D.Look.x * pow(clamp(x, 0.05, 2.0), 0.6));
	x = min(x, 1.8);
	return c / dot(c, vec3(0.2126, 0.7152, 0.0722)) * (x * x * x * x) * D.Fire.rgb * D.Fire.w;
}
// Light stopped per meter: x by the smoke, y by what burns. What stops light gives it off too, once it is hot: however
// deep a fire is, it is never brighter than Glow
const float kFlameDepth = 1.4;
vec2 Thickness(vec4 q) { return vec2(q.z * D.Smoke.w, min(q.w, 6.0) * kFlameDepth); }
// Light given off per meter
vec3 Emission(vec4 q) {
	if (q.x < 0.12) return vec3(0.0);
	vec2 s = Thickness(q);
	return Glow(q.x) * (s.x * 0.8 + s.y);
}
