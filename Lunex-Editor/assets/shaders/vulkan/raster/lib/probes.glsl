// Light probes (Renderer/Vulkan/SceneRenderer/Lighting/ProbeVolume): a grid around the camera whose probes the path
// tracer lights with full paths (bounces, sky through openings, emitters seen through other surfaces). Read as DDGI
// (Majercik et al. 2019): the 8 probes around the point, trilinear, with less weight for those behind the surface
// and almost none for those a wall hides from it (Chebyshev test against the distances each probe saw)
// Needs: frame.glsl (F.Probe*, uProbe*, PS), octahedral.glsl

const int kProbeIrradianceTile = 8, kProbeDistanceTile = 16;

int ProbeSlotOf(ivec3 cell, ivec3 dims) {
	ivec3 s = ((cell % dims) + dims) % dims;
	return s.x + dims.x * (s.y + dims.y * s.z);
}

// Light at P from the probes: `irradiance` around N (as EnvIrradiance), `reflected` along R (rgb what the surfaces
// send, a the share of sky). Returns how much to trust them: 0 outside the grid or where no probe is ready yet,
// fading to it across the last cell of the grid
float ProbeLight(vec3 P, vec3 N, vec3 V, vec3 R, out vec3 irradiance, out vec4 reflected) {
	irradiance = vec3(0.0);
	reflected = vec4(0.0);
	if (F.ProbeGrid.w < 0.5) return 0.0;
	float spacing = F.ProbeOrigin.w;
	ivec3 dims = ivec3(F.ProbeGrid.xyz);
	ivec3 first = ivec3(F.ProbeOrigin.xyz);
	int cols = int(F.ProbeParams.x);
	// Off the surface and towards the viewer: the probes' distances are not tested at the surface itself
	vec3 biased = P + (N * F.ProbeParams.y + V * F.ProbeParams.z) * spacing;
	vec3 g = biased / spacing - 0.5;   // probe of cell c at c
	vec3 inGrid = g - vec3(first);
	float edge = min(min(min(inGrid.x, inGrid.y), inGrid.z), min(min(float(dims.x) - 1.0 - inGrid.x, float(dims.y) - 1.0 - inGrid.y), float(dims.z) - 1.0 - inGrid.z));
	if (edge <= -1.0) return 0.0;
	ivec3 base = ivec3(floor(g));
	vec3 a = clamp(g - vec3(base), 0.0, 1.0);
	vec2 tileTexel = 1.0 / vec2(textureSize(uProbeIrradiance, 0));
	vec2 distanceTexel = 1.0 / vec2(textureSize(uProbeDistance, 0));
	float total = 0.0;
	for (int i = 0; i < 8; i++) {
		ivec3 offset = ivec3(i, i >> 1, i >> 2) & 1;
		ivec3 cell = base + offset;
		ivec3 rel = cell - first;
		if (any(lessThan(rel, ivec3(0))) || any(greaterThanEqual(rel, dims))) continue;
		int slot = ProbeSlotOf(cell, dims);
		ProbeSlot state = PS[slot];
		if (any(notEqual(state.Cell.xyz, cell)) || (state.Cell.w & 0xFFFF) == 0 || (state.Cell.w & 0x10000) != 0) continue;
		vec3 probe = (vec3(cell) + 0.5) * spacing + state.Offset.xyz;
		// Probes behind the surface: a smooth falloff instead of a cut
		float wrap = (dot(normalize(probe - P), N) + 1.0) * 0.5;
		float w = wrap * wrap + 0.2;
		// Hidden from the probe: it saw surfaces nearer than the point in that direction
		vec3 fromProbe = biased - probe;
		float dist = length(fromProbe);
		vec2 m = textureLod(uProbeDistance, TileUV(slot, cols, kProbeDistanceTile, fromProbe / max(dist, 1e-4), distanceTexel), 0.0).rg;
		if (dist > m.x) {
			float variance = abs(m.y - m.x * m.x);
			float d = dist - m.x;
			float chebyshev = variance / (variance + d * d);
			w *= max(chebyshev * chebyshev * chebyshev, 0.05);
		}
		// Small weights crushed (light leaking through thin walls)
		w = max(w, 1e-6);
		if (w < 0.2) w *= w * w / 0.04;
		vec3 tri = mix(1.0 - a, a, vec3(offset));
		w *= tri.x * tri.y * tri.z;
		irradiance += w * textureLod(uProbeIrradiance, TileUV(slot, cols, kProbeIrradianceTile, N, tileTexel), 0.0).rgb;
		reflected += w * textureLod(uProbeRadiance, TileUV(slot, cols, kProbeIrradianceTile, R, tileTexel), 0.0);
		total += w;
	}
	if (total < 1e-5) return 0.0;
	irradiance /= total;
	reflected /= total;
	return clamp(edge + 1.0, 0.0, 1.0);
}
