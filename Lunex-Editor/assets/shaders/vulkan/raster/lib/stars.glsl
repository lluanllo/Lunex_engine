// The sun, the moon and the stars of the Day Night Sky, one ray per pixel so that they are sharp (the light of the sky
// itself is baked: material_graph/atmosphere.glsl). Added over the sky; the alpha hides what the moon covers.
// PP.A: stars, seconds, Milky Way, how many stars. PP.B, PP.C: toward the sun and the moon, w their radius (radians).
// PP.M: columns 0-2 xyz world -> sphere of the stars; 0.w strength of the sun, 1.w darkness; column 3 air, dust, ozone
#include "../../../material_graph/atmosphere.glsl"

vec3 StarHash(vec3 p) {
	p = fract(p * vec3(0.1031, 0.1030, 0.0973));
	p += dot(p, p.yxz + 33.33);
	return fract((p.xxy + p.yxx) * p.zyx);
}
float SkyNoise(vec3 p) {
	vec3 c = floor(p), f = p - c;
	f = f * f * (3.0 - 2.0 * f);
	float v = 0.0;
	for (int i = 0; i < 8; i++) {
		vec3 o = vec3(i & 1, (i >> 1) & 1, i >> 2), w = mix(1.0 - f, f, o);
		v += StarHash(c + o + 7.0).x * w.x * w.y * w.z;
	}
	return v;
}
float SkyFbm(vec3 p) { float s = 0.0, a = 0.5; for (int i = 0; i < 5; i++) { s += a * SkyNoise(p); p = p * 2.03 + 3.7; a *= 0.5; } return s; }

// Stars in the cells of a cube around the viewer: one or none in each. `size`: radius on the screen, in cells
vec3 StarLayer(vec3 d, float cells, float share, float pixel, float seed, float seconds) {
	vec3 a = abs(d);
	vec2 uv; float face;
	if (a.x >= a.y && a.x >= a.z) { uv = d.yz / d.x; face = d.x > 0.0 ? 1.0 : 2.0; }
	else if (a.y >= a.z) { uv = d.xz / d.y; face = d.y > 0.0 ? 3.0 : 4.0; }
	else { uv = d.xy / d.z; face = d.z > 0.0 ? 5.0 : 6.0; }
	vec2 p = (uv * 0.5 + 0.5) * cells, cell = floor(p);
	vec3 h = StarHash(vec3(cell, face * 17.0 + seed));
	if (h.z > share) return vec3(0.0);
	vec3 k = StarHash(vec3(cell + 41.0, face * 31.0 + seed));
	float size = clamp(pixel * cells * 0.5, 0.01, 0.25);
	vec2 off = p - cell - mix(vec2(0.3), vec2(0.7), h.xy);
	float shape = exp(-dot(off, off) / (size * size));
	// (few bright ones, many hardly seen)
	float bright = min(0.035 * pow(max(1.0 - k.x, 1e-3), -0.9), 3.0);
	float twinkle = 1.0 + 0.35 * sin(seconds * (2.0 + 5.0 * k.z) + k.y * 40.0) * sin(seconds * 1.7 + k.x * 60.0);
	vec3 color = k.y < 0.3 ? mix(vec3(1.0, 0.72, 0.5), vec3(1.0, 0.92, 0.8), k.y / 0.3) : mix(vec3(1.0), vec3(0.7, 0.82, 1.0), (k.y - 0.3) / 0.7);
	return color * shape * bright * twinkle;
}

vec4 SkyBodies(vec2 uv) {
	if (F.Proj[3][3] != 0.0) return vec4(0.0);   // orthographic: the sky is one direction
	vec2 ndc = uv * 2.0 - 1.0;
	vec3 rd = normalize(transpose(mat3(F.View)) * vec3((ndc + F.Proj[2].xy) / vec2(F.Proj[0][0], F.Proj[1][1]), -1.0));
	float pixel = 2.0 * F.Viewport.w / abs(F.Proj[1][1]);   // radians across, in the middle of the view
	vec3 air = PP.M[3].xyz;
	float open = smoothstep(-0.012, 0.002, rd.y);
	if (open <= 0.0) return vec4(0.0);
	vec3 T = lnx_air_transmittance(LNX_AIR_EYE, rd, air, 16);
	vec3 light = vec3(0.0);
	float cover = 0.0;

	// Moon: a lit ball; its phase comes from where the sun is
	float r = max(PP.C.w, 1e-4), away = acos(clamp(dot(rd, PP.C.xyz), -1.0, 1.0));
	if (away < r + pixel) {
		vec3 side = normalize(cross(vec3(0.0, 1.0, 0.0) + PP.C.zxy * 1e-3, PP.C.xyz)), top = cross(PP.C.xyz, side);
		vec2 q = vec2(dot(rd, side), dot(rd, top)) / sin(r);
		float z = sqrt(max(1.0 - dot(q, q), 0.0));
		vec3 n = side * q.x + top * q.y - PP.C.xyz * z;      // of the side we see
		vec3 on = vec3(q, z);
		float seas = smoothstep(0.42, 0.6, SkyFbm(on * 1.9 + 4.0)), rough = SkyFbm(on * 9.0);
		float albedo = mix(1.0, 0.45, seas) * (0.75 + 0.5 * rough);
		float lit = smoothstep(0.0, 0.25, dot(n, PP.B.xyz));
		cover = 1.0 - smoothstep(r - pixel, r + pixel * 0.5, away);
		light += T * cover * albedo * (lit * mix(0.35, 1.6, PP.M[1].w) + 0.012 * PP.M[1].w) * vec3(1.0, 0.97, 0.9);
	}

	// Sun: far brighter than anything a screen shows; enough for the bloom to see it
	r = max(PP.B.w, 1e-4); away = acos(clamp(dot(rd, PP.B.xyz), -1.0, 1.0));
	if (away < r + pixel) {
		float edge = 1.0 - smoothstep(r - pixel, r + pixel * 0.5, away);
		float limb = 1.0 - 0.6 * (1.0 - sqrt(max(1.0 - pow(min(away / r, 1.0), 2.0), 0.0)));
		light += T * edge * limb * PP.M[0].w * 40.0 * (1.0 - cover);
	}

	if (PP.M[1].w > 0.001) {
		vec3 s = mat3(PP.M) * rd;
		// (the eye hardly sees color in light this faint: the air takes strength from the stars, not blue)
		vec3 Ts = mix(vec3(dot(T, vec3(0.2126, 0.7152, 0.0722))), T, 0.3);
		float share = PP.A.w;
		vec3 stars = StarLayer(s, 44.0, share * 0.4, pixel, 1.0, PP.A.y) * 1.6 + StarLayer(s.zxy, 110.0, share * 0.5, pixel, 5.0, PP.A.y) * 0.6;
		// The plane of the galaxy: a band of dust and of stars too far to be told apart
		const vec3 pole = vec3(0.483, 0.456, -0.747);
		float across = dot(s, pole) + (SkyFbm(s * 2.2 + 5.0) - 0.48) * 0.12;
		float wide = exp(-across * across / 0.05), core = exp(-across * across / 0.008);
		if (wide > 0.01 && PP.A.z > 0.0) {
			// Brighter toward the center of the galaxy, split by lanes of dust
			const vec3 center = normalize(vec3(-0.84, 0.0, -0.543));
			float bulge = 0.45 + 0.9 * pow(0.5 + 0.5 * dot(s, center), 3.0);
			float glow = 0.6 + 0.8 * SkyFbm(s * 6.0);
			float dust = smoothstep(0.42, 0.66, SkyFbm(s * vec3(5.0) + 11.0) + 0.12 * SkyFbm(s * 21.0)) * exp(-across * across / 0.012);
			vec3 haze = (vec3(0.62, 0.72, 1.0) * wide * 0.35 + vec3(1.0, 0.88, 0.74) * core) * glow * bulge * (1.0 - 0.85 * dust);
			light += Ts * haze * 0.075 * PP.A.z * (1.0 - cover);
			// Its nearest stars, a fine grain
			stars += StarLayer(s.yzx, 260.0, share * (0.4 + core), pixel, 9.0, PP.A.y) * 0.4 * wide * (1.0 - dust) * PP.A.z;
		}
		light += Ts * stars * PP.A.x * (1.0 - cover);
	}
	return vec4(light * open, 0.0);
}
