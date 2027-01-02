// What things of nature are covered with: bark, wood, leaves, petals, flesh, stone, crystal... (the nodes "Nature Surface",
// "Nature Growth" and "Nature Glow"). They read what Nature::Build leaves in the vertices (Lunex/src/Nature/Builder.h):
//   uv    leaves: 0..1 across and along. stems: turns around, meters along
//   uv1   x: one number per piece. y: 0 at the base, 1 at the tip (stems: the radius)
//   data  plants: sway, moment, trembling (stems: minus how far along they are), light. rocks and crystals: hollow 0 to
//         edge 1, meters across the layers, vein, light
// Little noise on purpose: every ray that finds a leaf asks for this. Heights are in meters

struct LnxNature { vec3 Color; float Height; float Roughness; float Alpha; float Marks; float Edge; float Light; };

LnxNature lnx_nature(vec3 color, float roughness, vec4 data) {
	return LnxNature(color, 0.0, roughness, 1.0, 0.0, 0.0, mix(0.3, 1.0, clamp(data.w, 0.0, 1.0)));
}
// How much of a detail of that size (metres) is worth drawing here: by the distance (a pixel of a screen is about a
// thousandth of it), so that it does not shimmer and nothing changes far away
float lnx_nature_near(float metres) {
	return 1.0 - smoothstep(metres * 0.3, metres * 1.1, length(LNX_VIEWPOS - LNX_POS) * 0.001);
}
// Around a stem without a seam: the circle it goes around, and along it
vec3 lnx_nature_round(vec2 uv, vec2 uv1) {
	float a = uv.x * 6.2831853;
	return vec3(vec2(cos(a), sin(a)) * uv1.y + uv1.x * 17.0, uv.y);
}

LnxNature lnx_nature_bark(vec2 uv, vec2 uv1, vec4 data, vec3 color, vec3 inside, float size, float roughness) {
	LnxNature s = lnx_nature(color, roughness, data);
	vec3 p = lnx_nature_round(uv, uv1) / size;
	vec3 q = vec3(p.xy * 11.0, p.z * 2.2);
	q.xy += lnx_gnoise(p * 4.0) * 0.9;
	float ridge = smoothstep(0.0, 0.34, abs(lnx_gnoise(q))), minor = smoothstep(0.0, 0.3, abs(lnx_gnoise(q * vec3(2.3, 2.3, 3.4) + 7.0)));
	float fine = lnx_gnoise(q * vec3(7.0, 7.0, 9.0)), plate = smoothstep(0.0, 0.1, abs(lnx_gnoise(vec3(p.xy * 6.0, p.z * 9.0) + 3.0)));
	float h = ridge * (0.62 + 0.38 * minor) * (0.78 + 0.22 * plate);
	s.Color = mix(color * 0.24, mix(color, inside, 0.22 * (1.0 - minor)), h) * (1.0 + 0.34 * fine);
	s.Height = (h + fine * 0.13) * min(0.022 * size, uv1.y * 0.22);
	s.Light *= mix(0.55, 1.0, h);
	s.Marks = 1.0 - ridge;
	return s;
}

LnxNature lnx_nature_smooth_bark(vec2 uv, vec2 uv1, vec4 data, vec3 color, vec3 inside, float size, float roughness) {
	LnxNature s = lnx_nature(color, roughness, data);
	vec3 p = lnx_nature_round(uv, uv1) / size;
	float lines = smoothstep(0.24, 0.42, lnx_gnoise(vec3(p.xy * 7.0, p.z * 46.0))), scar = smoothstep(0.3, 0.44, lnx_gnoise(vec3(p.xy * 5.0, p.z * 3.4) + 5.0));
	float tone = lnx_gnoise(vec3(p.xy * 3.0, p.z * 1.1) + 11.0), old = max(lines * 0.75, scar);
	s.Color = mix(color * (1.0 + 0.22 * tone), mix(inside, color, 0.25) * 0.16, old * smoothstep(0.004, 0.02, uv1.y));
	s.Height = (scar * 0.7 - lines * 0.5 + tone * 0.2) * min(0.005 * size, uv1.y * 0.08);
	s.Roughness = clamp(roughness + old * 0.25, 0.0, 1.0);
	s.Marks = old;
	return s;
}

// Without its bark: the fibres
LnxNature lnx_nature_wood(vec2 uv, vec2 uv1, vec4 data, vec3 color, vec3 inside, float size, float roughness) {
	LnxNature s = lnx_nature(color, roughness, data);
	vec3 p = lnx_nature_round(uv, uv1) / size;
	p.xy += lnx_gnoise(vec3(p.xy * 2.0, p.z * 1.4)) * 0.03;
	float fibre = lnx_gnoise(vec3(p.xy * 42.0, p.z * 2.0)), crack = 1.0 - smoothstep(0.0, 0.06, abs(lnx_gnoise(vec3(p.xy * 13.0, p.z * 0.9) + 3.0)));
	s.Color = mix(mix(color, inside, 0.5 + 0.5 * fibre), color * 0.13, crack * 0.85);
	s.Height = (fibre * 0.25 - crack) * min(0.008 * size, uv1.y * 0.15);
	s.Light *= 1.0 - crack * 0.4;
	s.Marks = crack;
	return s;
}

// Where it was sawn or broken: its rings
LnxNature lnx_nature_cut(vec2 uv, vec2 uv1, vec4 data, vec3 color, vec3 inside, float size, float roughness) {
	LnxNature s = lnx_nature(inside, roughness, data);
	// Its heart is never in the middle, good years are wide, and it cracks from the heart out, some cracks further than others
	vec2 off = 0.16 * (vec2(fract(uv1.x * 17.31), fract(uv1.x * 41.77)) - 0.5);
	float edge = length(uv), r = length(uv - off * (1.0 - edge)), warp = lnx_gnoise(vec3(uv * 2.2, uv1.x * 31.0)), wave = lnx_gnoise(vec3(uv * 8.0, uv1.x * 9.0)), d = r + warp * 0.09 + wave * 0.018;
	float year = (d + 0.055 * lnx_gnoise(vec3(d * 6.0, uv1.x * 19.0, 2.0)) + 0.02 * lnx_gnoise(vec3(d * 21.0, uv1.x * 7.0, 5.0))) * 17.0 / size, in_year = fract(year);
	float ring = 1.0 - smoothstep(0.25, 0.9, in_year) * (1.0 - smoothstep(0.92, 1.0, in_year));   // slowly darker, light at once
	vec2 way = (uv - off) / max(r, 1e-4);
	float reach = 0.45 + 0.9 * lnx_gnoise(vec3(way * 1.7, uv1.x * 5.0 + 3.0)), bent = lnx_gnoise(vec3(way * 2.6 + wave * 0.12, uv1.x * 13.0));
	float check = (1.0 - smoothstep(0.0, 0.02 + 0.03 * r, abs(bent) * (0.35 + r))) * (1.0 - smoothstep(reach, reach + 0.12, r));
	float saw = lnx_gnoise(vec3(uv.x * 3.0, uv.y * 60.0, uv1.x)), pores = lnx_gnoise(vec3(uv * 90.0, uv1.x)), stain = smoothstep(0.05, 0.45, lnx_gnoise(vec3(uv * 1.5, uv1.x * 53.0)));
	s.Color = mix(inside * 0.55, inside, 0.25 + 0.75 * ring) * mix(vec3(0.66, 0.56, 0.5), vec3(1.0), smoothstep(0.3, 0.62, d + wave * 0.06)) * (1.0 + 0.14 * saw + 0.14 * pores);
	s.Color = mix(s.Color, vec3(dot(s.Color, vec3(0.3, 0.5, 0.2))) * vec3(0.78, 0.76, 0.72), 0.55 * stain);   // (the rain turns it grey)
	s.Color = mix(s.Color, color * 0.5, smoothstep(0.92, 0.95, edge + warp * 0.03)) * (1.0 - 0.85 * check);
	s.Height = (ring * 0.2 - check) * 0.003 * size;
	s.Marks = check;
	return s;
}

LnxNature lnx_nature_leaf(vec2 uv, vec2 uv1, vec4 data, vec3 color, vec3 second, float size, float roughness) {
	LnxNature s = lnx_nature(color, roughness, data);
	float x = abs(uv.x * 2.0 - 1.0), n = 8.0 / size;
	float middle = 1.0 - smoothstep(0.02, 0.075, x * (0.6 + uv.y)), at = abs(fract((uv.y - x * 0.36 + x * x * 0.1) * n) - 0.5);
	float side = (1.0 - smoothstep(0.03, 0.13, at)) * (1.0 - smoothstep(0.55, 0.98, x)) * 0.75, vein = max(middle, side);
	color = mix(color, second, clamp(uv1.x * 0.75 + uv.y * 0.3 - 0.2, 0.0, 1.0)) * (0.82 + 0.36 * fract(uv1.x * 7.31));
	// (between the veins it is a little swollen)
	s.Color = mix(color * (0.9 + 0.2 * at * 2.0), color * 1.35 + second * 0.12, vein * 0.55);
	s.Height = (at * 0.5 - vein * 0.35) * 0.0012 * size;
	s.Roughness = clamp(roughness + vein * 0.1, 0.0, 1.0);
	s.Marks = vein;
	s.Edge = smoothstep(0.55, 0.95, x);
	return s;
}

LnxNature lnx_nature_petal(vec2 uv, vec2 uv1, vec4 data, vec3 color, vec3 second, float size, float roughness) {
	LnxNature s = lnx_nature(color, roughness, data);
	float x = uv.x * 2.0 - 1.0, line = 0.5 + 0.5 * sin(x * 34.0 / size + sin(uv.y * 9.0 + uv1.x * 6.0) * 0.7);
	s.Color = mix(second, color * (0.9 + 0.2 * uv1.x), smoothstep(0.04, 0.5, uv.y + line * 0.1)) * (0.86 + 0.16 * line);
	s.Height = line * 0.00025 * size;
	s.Marks = smoothstep(0.75, 0.95, line);
	s.Edge = smoothstep(0.6, 0.95, abs(x));
	return s;
}

// A twig of a conifer in one sheet: the needles are cut out of it
LnxNature lnx_nature_needles(vec2 uv, vec2 uv1, vec4 data, vec3 color, vec3 second, float size, float count, float roughness) {
	LnxNature s = lnx_nature(color, roughness, data);
	float x = uv.x * 2.0 - 1.0, a = abs(x), at = (uv.y - a * 0.17) * count + (x > 0.0 ? 0.5 : 0.0), d = abs(fract(at) - 0.5) * 2.0;
	float lit = 1.0 - d, twig = 1.0 - smoothstep(0.03, 0.045, a);
	s.Alpha = max(twig * step(uv.y, 0.97), step(d, 0.62 * (1.0 - a * a * a)) * step(0.0, at)) > 0.5 ? 1.0 : 0.0;
	s.Color = mix(color, second, clamp(a * 0.6 + uv1.x * 0.5 - 0.15, 0.0, 1.0)) * (0.62 + 0.55 * lit);
	s.Color = mix(s.Color, vec3(0.12, 0.075, 0.045), twig);
	s.Edge = smoothstep(0.7, 0.95, a);
	return s;
}

LnxNature lnx_nature_flesh(vec3 position, vec2 uv, vec2 uv1, vec4 data, vec3 color, vec3 second, float size, float roughness) {
	LnxNature s = lnx_nature(color, roughness, data);
	vec3 p = position / size;
	float spot = smoothstep(0.12, 0.34, lnx_gnoise(p * 22.0 + uv1.x * 19.0)), tone = lnx_gnoise(p * 6.0), pore = lnx_gnoise(p * 130.0);
	s.Color = mix(color * (1.0 + 0.25 * tone), second, spot * 0.8) * (1.0 + 0.1 * pore);
	s.Height = (spot * 0.8 + pore * 0.12) * 0.002 * size;
	s.Marks = spot;
	return s;
}

// A ring for each season, from where it was born to its edge: shelves of a trunk, shells
LnxNature lnx_nature_bands(vec3 position, vec2 uv, vec2 uv1, vec4 data, vec3 color, vec3 second, vec3 inside, float size, float roughness) {
	LnxNature s = lnx_nature(color, roughness, data);
	vec3 p = position / size;
	float warp = lnx_gnoise(p * 9.0), t = uv.y + warp * 0.05, tone = lnx_gnoise(vec3(t * 7.0, uv1.x * 23.0, 1.0)), fine = lnx_gnoise(vec3(t * 34.0, uv1.x * 11.0, 4.0)), hair = lnx_gnoise(p * 120.0);
	s.Color = mix(color, second, clamp(0.35 + tone * 1.5 + fine * 0.5, 0.0, 1.0)) * (1.0 + 0.16 * hair + 0.12 * warp);
	s.Color = mix(s.Color, inside, smoothstep(0.84, 0.97, t));   // what grew last is pale
	s.Height = (tone * 0.5 + fine * 0.35 + hair * 0.08) * 0.004 * size;
	s.Marks = smoothstep(0.1, 0.4, fine);
	s.Edge = smoothstep(0.8, 0.96, t);
	return s;
}

// Under the cap of a mushroom
LnxNature lnx_nature_gills(vec2 uv, vec2 uv1, vec4 data, vec3 color, vec3 inside, float size, float roughness) {
	LnxNature s = lnx_nature(inside, roughness, data);
	float line = abs(fract(uv.x * floor(56.0 / size)) - 0.5) * 2.0;
	s.Color = mix(inside * 0.38, inside, smoothstep(0.1, 0.8, line));
	s.Light *= mix(0.5, 1.0, line);
	s.Marks = line;
	return s;
}

LnxNature lnx_nature_stone(vec3 position, vec2 uv1, vec4 data, vec3 color, vec3 inside, vec3 vein, float size, float roughness, bool layers) {
	LnxNature s = lnx_nature(color, roughness, data);
	vec3 p = position / size + uv1.x * 23.0;
	float large = lnx_gnoise(p * 1.9) * 0.6 + lnx_gnoise(p * 4.7) * 0.4, grain = lnx_gnoise(p * 26.0), speck = lnx_gnoise(p * 95.0);
	s.Color = mix(color, inside, clamp(0.42 - large * 1.1, 0.0, 0.85));
	s.Height = (grain * 0.55 + speck * 0.2) * 0.009 * size;
	if (layers) {
		float h = data.y / size + large * 0.05, band = lnx_gnoise(vec3(h * 5.0, uv1.x * 9.0, 0.5)), thin = lnx_gnoise(vec3(h * 31.0, 0.5, uv1.x * 5.0));
		s.Color = mix(s.Color, inside, smoothstep(-0.05, 0.35, band) * 0.65) * (1.0 + thin * 0.42);
		s.Height += thin * 0.007 * size;
	}
	s.Color *= 1.0 + grain * 0.24 + speck * 0.26;
	// Dust in the hollows, bare stone in the edges
	s.Color *= mix(0.5, 1.0, smoothstep(0.18, 0.5, data.x));
	s.Edge = smoothstep(0.58, 0.85, data.x + grain * 0.1);
	s.Color = mix(s.Color, color * 1.4 + 0.02, s.Edge * 0.5);
	s.Marks = smoothstep(0.55, 0.85, data.z + grain * 0.16);
	s.Color = mix(s.Color, vein * (0.75 + 0.35 * speck), s.Marks);
	s.Roughness = clamp(roughness - s.Marks * 0.35 + grain * 0.1, 0.05, 1.0);
	return s;
}

// Light goes into it: what is seen are the veils and cracks inside, that move as one walks around it
LnxNature lnx_nature_crystal(vec3 position, vec3 view, vec3 normal, vec2 uv1, vec4 data, vec3 color, vec3 second, float size, float roughness) {
	LnxNature s = lnx_nature(color, roughness, data);
	vec3 into = refract(-view, normal, 0.645), a = (position + into * 0.02 * size) / size + uv1.x * 9.0, b = (position + into * 0.06 * size) / size + uv1.x * 9.0;
	float cloud = 0.5 + 0.5 * lnx_gnoise(b * 9.0), veil = 1.0 - smoothstep(0.0, 0.05, abs(lnx_gnoise(a * vec3(15.0, 6.0, 15.0)))), root = 1.0 - smoothstep(0.0, 0.75, uv1.y + (cloud - 0.5) * 0.7);
	float facing = 1.0 - clamp(dot(view, normal), 0.0, 1.0);
	s.Color = mix(color * (0.45 + 0.75 * cloud), second, root * 0.8);
	s.Color = mix(s.Color, second, veil * 0.35 + facing * facing * 0.35);
	s.Edge = smoothstep(0.6, 0.95, data.x);
	s.Color = mix(s.Color, second * 1.1, s.Edge * 0.5);
	s.Marks = max(veil, root * 0.6);
	return s;
}

LnxNature lnx_nature_ore(vec3 position, vec2 uv1, vec4 data, vec3 color, vec3 inside, float size, float roughness) {
	LnxNature s = lnx_nature(color, roughness, data);
	vec3 p = position / size + uv1.x * 11.0;
	float line = lnx_gnoise(vec3(p.x * 3.0, p.y * 90.0, p.z * 3.0)), tarnish = smoothstep(0.1, 0.5, lnx_gnoise(p * 14.0));
	s.Color = mix(color, inside, tarnish * 0.55) * (1.0 + line * 0.12);
	s.Roughness = clamp(roughness + tarnish * 0.3 + line * 0.06, 0.03, 1.0);
	s.Height = line * 0.0007 * size;
	s.Edge = smoothstep(0.6, 0.95, data.x);
	s.Marks = tarnish;
	return s;
}

// ---- Photographs (Lunex/src/Nature/Scan.h). `s`: ambient occlusion, roughness, height (or the mask of what has holes)

// From three sides, in meters: up in the picture is up in the stone. `tile`: pictures in a meter
vec3 lnx_nature_sides(vec3 o) { vec3 w = o * o; w *= w; return w / max(w.x + w.y + w.z, 1e-5); }
vec4 lnx_nature_box(sampler2D t, vec3 p, vec3 o, vec2 tile, vec2 off) {
	vec3 w = lnx_nature_sides(o);
	return LNX_TEXTURE(t, p.zy * tile + off) * w.x + LNX_TEXTURE(t, p.xz * tile + off) * w.y + LNX_TEXTURE(t, p.xy * tile + off) * w.z;
}
// Each side bends its own normal with that of the object ("whiteout" blend): flat pictures leave it as it was, and the
// slopes of both add up instead of washing each other out
vec3 lnx_nature_box_normal(sampler2D t, vec3 p, vec3 o, vec2 tile, vec2 off, float relief) {
	vec3 w = lnx_nature_sides(o);
	vec2 a = (LNX_TEXTURE(t, p.zy * tile + off).xy * 2.0 - 1.0), b = (LNX_TEXTURE(t, p.xz * tile + off).xy * 2.0 - 1.0), c = (LNX_TEXTURE(t, p.xy * tile + off).xy * 2.0 - 1.0);
	vec3 za = sqrt(max(1.0 - vec3(dot(a, a), dot(b, b), dot(c, c)), 0.05));
	a *= relief; b *= relief; c *= relief;
	vec3 nx = vec3(za.x * o.x, a.y + o.y, a.x + o.z), ny = vec3(b.x + o.x, za.y * o.y, b.y + o.z), nz = vec3(c.x + o.x, c.y + o.y, za.z * o.z);
	return normalize(nx * w.x + ny * w.y + nz * w.z);
}

// A picture that tiles is not seen to: at each place one of several copies of it, moved (never turned: grain keeps its
// way), passes into the next one where a noise of the space says (Quilez). What stands higher wins the border, as plates
// of bark over their cracks. p: the place, in pictures
struct LnxCopies { vec2 A; vec2 B; float T; };
LnxCopies lnx_nature_copies(vec3 p) {
	float k = clamp(0.5 + 0.85 * lnx_gnoise(p * 1.4), 0.0, 0.999) * 7.0, i = floor(k);
	return LnxCopies(fract(sin(vec2(3.1, 7.3) * i) * 17.13), fract(sin(vec2(3.1, 7.3) * (i + 1.0)) * 17.13), fract(k));
}
float lnx_nature_higher(float t, float a, float b) { return smoothstep(0.3, 0.7, t + (b - a) * t * (1.0 - t) * 3.0); }

struct LnxPhoto { vec3 Color; vec3 Surface; vec3 Normal; };
// Around a stem (Normal: as in the picture). Up close the same picture, smaller, gives it a finer grain
LnxPhoto lnx_nature_photo(sampler2D color, sampler2D surface, sampler2D normal, vec2 uv, vec3 p, float mean) {
	LnxCopies c = lnx_nature_copies(p);
	vec3 a = LNX_TEXTURE(surface, uv + c.A).rgb, b = LNX_TEXTURE(surface, uv + c.B).rgb;
	float t = lnx_nature_higher(c.T, a.z, b.z), near = lnx_nature_near(0.006);
	LnxPhoto m;
	m.Surface = mix(a, b, t);
	m.Color = mix(LNX_TEXTURE(color, uv + c.A).rgb, LNX_TEXTURE(color, uv + c.B).rgb, t);
	vec2 n = mix(LNX_TEXTURE(normal, uv + c.A).xy, LNX_TEXTURE(normal, uv + c.B).xy, t) * 2.0 - 1.0;
	vec2 fine = uv * 5.3 + 0.37;
	float grain = dot(LNX_TEXTURE(color, fine).rgb, vec3(0.2126, 0.7152, 0.0722)) / max(mean, 1e-3);
	m.Color *= mix(1.0, clamp(grain, 0.4, 1.7), 0.45 * near);
	n = n * (1.0 + 0.25 * near) + (LNX_TEXTURE(normal, fine).xy * 2.0 - 1.0) * 0.7 * near;
	m.Normal = normalize(vec3(n, sqrt(max(1.0 - dot(n, n), 0.15)))) * 0.5 + 0.5;
	return m;
}
// From three sides (Normal: of the object)
LnxPhoto lnx_nature_photo_sides(sampler2D color, sampler2D surface, sampler2D normal, vec3 p, vec3 o, vec2 tile, float mean, float relief) {
	LnxCopies c = lnx_nature_copies(p * tile.x);
	vec3 a = lnx_nature_box(surface, p, o, tile, c.A).rgb, b = lnx_nature_box(surface, p, o, tile, c.B).rgb;
	float t = lnx_nature_higher(c.T, a.z, b.z), near = lnx_nature_near(0.006);
	LnxPhoto m;
	m.Surface = mix(a, b, t);
	m.Color = mix(lnx_nature_box(color, p, o, tile, c.A).rgb, lnx_nature_box(color, p, o, tile, c.B).rgb, t);
	vec3 bent = normalize(mix(lnx_nature_box_normal(normal, p, o, tile, c.A, relief), lnx_nature_box_normal(normal, p, o, tile, c.B, relief), t));
	float grain = dot(lnx_nature_box(color, p, o, tile * 5.3, vec2(0.37)).rgb, vec3(0.2126, 0.7152, 0.0722)) / max(mean, 1e-3);
	m.Color *= mix(1.0, clamp(grain, 0.4, 1.7), 0.45 * near);
	m.Normal = normalize(bent + (lnx_nature_box_normal(normal, p, o, tile * 5.3, vec2(0.37), relief) - o) * 0.6 * near);
	return m;
}
LnxNature lnx_nature_scan(vec3 photo, vec3 s, vec3 position, vec2 uv1, vec4 data, vec3 color, vec3 second, vec3 vein, float mean, float tint, float roughness, float deep, bool stone, bool holes) {
	LnxNature n = lnx_nature(color, clamp(s.y * roughness, 0.03, 1.0), data);
	float light = dot(photo, vec3(0.2126, 0.7152, 0.0722)) / max(mean, 1e-3), own = fract(uv1.x * 7.31);
	n.Color = mix(photo, mix(color, second, clamp(uv1.x * 1.3 - 0.3, 0.0, 1.0)) * light, clamp(tint, 0.0, 1.0));
	n.Light *= s.x;
	if (stone) {
		// Dust in the hollows and bare edges, and a tone that changes from place to place: the picture is not seen to repeat
		float wide = lnx_gnoise(position * 0.45 + uv1.x * 9.0);
		n.Edge = smoothstep(0.58, 0.85, data.x);
		n.Color *= mix(0.55, 1.0, smoothstep(0.15, 0.5, data.x)) * (1.0 + 0.3 * wide) * (1.0 + 0.25 * n.Edge);
		n.Marks = smoothstep(0.55, 0.85, data.z);
		n.Color = mix(n.Color, vein * (0.7 + 0.3 * light), n.Marks);
		n.Roughness = clamp(n.Roughness - n.Marks * 0.35, 0.05, 1.0);
	}
	else n.Color *= 0.84 + 0.32 * own;
	// (up close what is deep in it is darker: less light gets there)
	if (!holes) n.Color *= mix(1.0, 0.55 + 0.6 * smoothstep(0.1, 0.65, s.z), 0.8 * lnx_nature_near(0.012));
	n.Height = holes ? 0.0 : (s.z - 0.5) * deep;
	n.Alpha = holes ? smoothstep(0.3, 0.6, s.z) : 1.0;
	return n;
}

// Moss, lichen or snow where it looks at the sky and in the hollows. `amount` 0..1
// under: the height of what it covers, metres. It fills what is low before what stands out
vec4 lnx_nature_growth(vec3 position, vec3 normal, float under, float amount, float size) {
	vec3 p = position / size;
	float hollow = 0.5 + clamp(under / (0.014 * size), -0.5, 0.5) * mix(0.35, 1.0, lnx_nature_near(0.012));
	float large = lnx_gnoise(p * 2.6) * 0.65 + lnx_gnoise(p * 8.0) * 0.35, small = lnx_gnoise(p * 70.0);
	float there = smoothstep(0.0, 0.22, normal.y * 0.75 + (0.5 - hollow) * 0.7 + large * 0.9 + small * 0.2 - 1.35 + amount * 2.1) * step(1e-4, amount);
	return vec4(there, 0.62 + 0.55 * (small * 0.5 + 0.5) + large * 0.3, there * (0.006 + 0.005 * small) * size, 0.0);
}

// How much of its light each place gives. where: 0 all, 1 tips, 2 veins, 3 spots, 4 edges
float lnx_nature_glow(int where, vec3 position, float along, float marks, float edge, float random, float size, float pulse, float time) {
	float there = 1.0;
	if (where == 1) there = smoothstep(0.55, 1.0, along);
	else if (where == 2) there = marks >= 0.0 ? marks : 1.0 - smoothstep(0.03, 0.12, abs(lnx_gnoise(position / size * 14.0 + random * 13.0)));
	else if (where == 3) there = smoothstep(0.3, 0.42, lnx_gnoise(position / size * 24.0 + random * 13.0));
	else if (where == 4) there = edge;
	// (a wave that goes from the base to the tip)
	return there * mix(1.0, 0.36 + 0.64 * pow(0.5 + 0.5 * sin(along * 7.0 - time * 2.6 * pulse + random * 6.2831853), 2.0), step(1e-3, pulse));
}

// Lichens (Parts/Lichen.cpp). uv.x says which face: 0 a lobe or a strap, 1 under its raised edge, 2 a cup or disc,
// 3 a crust, cracked in small plates. uv.y: 0 at the middle of the colony, 1 at its edge
LnxNature lnx_nature_lichen(vec3 position, vec2 uv, vec2 uv1, vec4 data, vec3 color, vec3 second, vec3 under, float size, float roughness) {
	LnxNature s = lnx_nature(color, roughness, data);
	vec3 p = position / size + uv1.x * 7.0;
	int face = int(uv.x * 0.5);
	float tone = lnx_gnoise(p * 140.0), grain = lnx_gnoise(p * 420.0), margin = smoothstep(0.75, 1.0, uv.y);
	// (the old middle is darker, the growing edge pale)
	s.Color = color * (0.85 + 0.3 * fract(uv1.x * 7.31)) * (1.0 + 0.25 * tone) * mix(0.58, 1.0, smoothstep(0.0, 0.6, uv.y));
	s.Color = mix(s.Color, color * 1.45 + 0.035, margin * 0.75);
	// (each colony has its own cast, and is blotched)
	float cast_ = fract(uv1.x * 13.7) - 0.5, blotch = lnx_gnoise(p * 45.0);
	s.Color *= vec3(1.0 + 0.24 * cast_, 1.0, 1.0 - 0.28 * cast_) * (1.0 + 0.3 * blotch);
	s.Height = grain * 0.0003 * size;
	if (face == 1) s.Color = under * (1.0 + 0.2 * grain);
	else if (face == 2) s.Color = second * (1.0 + 0.2 * grain);
	else if (face == 3) {
		float crack = 1.0 - smoothstep(0.0, 0.09, abs(lnx_gnoise(p * 230.0)));
		s.Color *= 1.0 - 0.45 * crack;
		s.Height -= crack * 0.0004 * size;
		s.Marks = crack;
	}
	// Up close it is a crust with a body: small swollen fields with creases between them, and a rim that stands up
	float near = lnx_nature_near(0.007 * size);
	if (near > 0.0 && face != 1) {
		float crease = 1.0 - smoothstep(0.0, 0.22, abs(lnx_gnoise(p * 105.0 + lnx_gnoise(p * 55.0) * 1.7))), swell = lnx_gnoise(p * 60.0 + 4.0);
		s.Height += (swell * 0.0013 - crease * 0.001 + margin * 0.0008) * size * near;
		s.Color *= mix(1.0, (1.18 - 0.4 * crease) * (1.0 + 0.3 * swell), near);
		s.Light *= 1.0 - 0.35 * crease * near;
	}
	s.Edge = margin;
	return s;
}
