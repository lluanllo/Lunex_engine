// Material graph library: Procedural textures of Blender 4: fractal noise in 1-4D, Voronoi, wave, brick, magic, Gabor, sky; colour of light

// ---------------- Blender 4.x node library (textures, converters, vectors) ----------------
float lnx_hash_u(uvec4 q) {
	uint h = q.x * 0x9E3779B1u ^ q.y * 0x85EBCA77u ^ q.z * 0xC2B2AE3Du ^ q.w * 0x27D4EB2Fu;
	h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
	return float(h) / 4294967295.0;
}
float lnx_hash14(vec4 p) { return lnx_hash_u(floatBitsToUint(p)); }

// Signed gradient noise in 1-4 dimensions (4D: the W axis shifts the 3D domain)
float lnx_snoise(vec3 p, float w, int dims) {
	if (dims == 1) return lnx_gnoise(vec3(w, 0.37, 0.71));
	if (dims == 2) return lnx_gnoise(vec3(p.xy, 0.0));
	if (dims == 4) return lnx_gnoise(p + vec3(w * 0.731, w * 1.379, w * 0.537));
	return lnx_gnoise(p);
}

// Blender fractal noise: 0 Multifractal, 1 Ridged, 2 Hybrid, 3 fBM, 4 Hetero Terrain
float lnx_fractal(vec3 p, float w, int dims, float detail, float roughness, float lacunarity, float offset, float gain, int type, bool normalizeFbm) {
	detail = clamp(detail, 0.0, 15.0);
	roughness = max(roughness, 0.0);
	int n = int(detail);
	float rmd = detail - floor(detail);
	if (type == 3) {
		float fscale = 1.0, amp = 1.0, maxamp = 0.0, sum = 0.0;
		for (int i = 0; i <= 15; i++) {
			if (i > n) break;
			sum += lnx_snoise(p * fscale, w * fscale, dims) * amp;
			maxamp += amp; amp *= roughness; fscale *= lacunarity;
		}
		if (rmd != 0.0) {
			float sum2 = sum + lnx_snoise(p * fscale, w * fscale, dims) * amp;
			return normalizeFbm ? mix(0.5 * sum / maxamp + 0.5, 0.5 * sum2 / (maxamp + amp) + 0.5, rmd) : mix(sum, sum2, rmd);
		}
		return normalizeFbm ? 0.5 * sum / maxamp + 0.5 : sum;
	}
	if (type == 0) {
		float value = 1.0, pwr = 1.0;
		for (int i = 0; i <= 15; i++) {
			if (i > n) break;
			value *= (pwr * lnx_snoise(p, w, dims) + 1.0); pwr *= roughness; p *= lacunarity; w *= lacunarity;
		}
		if (rmd != 0.0) value *= (rmd * pwr * lnx_snoise(p, w, dims) + 1.0);
		return value;
	}
	if (type == 4) {
		float pwr = roughness;
		float value = offset + lnx_snoise(p, w, dims);
		p *= lacunarity; w *= lacunarity;
		for (int i = 1; i <= 15; i++) {
			if (i > n) break;
			float inc = (lnx_snoise(p, w, dims) + offset) * pwr * value;
			value += inc; pwr *= roughness; p *= lacunarity; w *= lacunarity;
		}
		if (rmd != 0.0) value += rmd * (lnx_snoise(p, w, dims) + offset) * pwr * value;
		return value;
	}
	if (type == 2) {
		float pwr = 1.0, value = 0.0, weight = 1.0;
		for (int i = 0; i <= 15; i++) {
			if (i > n || weight <= 0.001) break;
			weight = min(weight, 1.0);
			float signal = (lnx_snoise(p, w, dims) + offset) * pwr;
			pwr *= roughness; value += weight * signal; weight *= gain * signal; p *= lacunarity; w *= lacunarity;
		}
		if (rmd != 0.0 && weight > 0.001) { weight = min(weight, 1.0); value += rmd * weight * (lnx_snoise(p, w, dims) + offset) * pwr; }
		return value;
	}
	// Ridged multifractal
	float pwr = roughness;
	float signal = offset - abs(lnx_snoise(p, w, dims));
	signal *= signal;
	float value = signal, weight = 1.0;
	for (int i = 1; i <= 15; i++) {
		if (i > n) break;
		p *= lacunarity; w *= lacunarity;
		weight = clamp(signal * gain, 0.0, 1.0);
		signal = offset - abs(lnx_snoise(p, w, dims));
		signal *= signal; signal *= weight;
		value += signal * pwr; pwr *= roughness;
	}
	return value;
}

vec4 lnx_noise4(vec3 p, float w, int dims, float scale, float detail, float roughness, float lacunarity, float offset, float gain, float distortion, int type, bool normalizeFbm) {
	p *= scale; w *= scale;
	if (distortion != 0.0) {
		p += vec3(lnx_snoise(p + vec3(13.5, 2.1, 7.7), w, dims), lnx_snoise(p + vec3(-7.1, 3.3, 1.9), w, dims), lnx_snoise(p + vec3(3.3, -9.2, 5.4), w, dims)) * distortion;
		w += lnx_snoise(p + vec3(1.7, 9.2, 3.1), w, dims) * distortion;
	}
	float f = lnx_fractal(p, w, dims, detail, roughness, lacunarity, offset, gain, type, normalizeFbm);
	vec3 c = vec3(f,
		lnx_fractal(p + vec3(5.2, 1.3, 7.7), w + 3.1, dims, detail, roughness, lacunarity, offset, gain, type, normalizeFbm),
		lnx_fractal(p + vec3(1.7, 9.2, 3.1), w + 6.7, dims, detail, roughness, lacunarity, offset, gain, type, normalizeFbm));
	return vec4(c, f);
}

// ---- Voronoi (F1, F2, Smooth F1, Distance to Edge, N-Sphere Radius; Euclidean/Manhattan/Chebychev/Minkowski) ----
float lnx_vdist(vec3 a, int metric, float e) {
	a = abs(a);
	if (metric == 1) return a.x + a.y + a.z;
	if (metric == 2) return max(a.x, max(a.y, a.z));
	if (metric == 3) return pow(pow(a.x, e) + pow(a.y, e) + pow(a.z, e), 1.0 / max(e, 1e-4));
	return length(a);
}

void lnx_voronoi_cell(vec3 p, float randomness, int feature, int metric, float exponent, float smoothness, bool isFlat,
                      out float dist, out vec3 col, out vec3 pos, out float radius) {
	vec3 cell = floor(p);
	vec3 local = p - cell;
	randomness = clamp(randomness, 0.0, 1.0);
	float d1 = 8.0, d2 = 8.0;
	vec3 p1 = vec3(0.0), c1 = cell, p2 = vec3(0.0);
	int zr = isFlat ? 0 : 1;
	if (feature == 2) {
		// Smooth F1 (Blender)
		float s = clamp(smoothness * 0.5, 0.0, 0.5);
		float sd = 8.0; vec3 sc = vec3(0.0), sp = vec3(0.0); float h = -1.0;
		int zr2 = isFlat ? 0 : 2;
		for (int z = -zr2; z <= zr2; z++) for (int y = -2; y <= 2; y++) for (int x = -2; x <= 2; x++) {
			vec3 off = vec3(float(x), float(y), float(z));
			vec3 pt = off + lnx_hash33(cell + off) * randomness;
			if (isFlat) pt.z = 0.0;
			float d = lnx_vdist(pt - local, metric, exponent);
			h = h == -1.0 ? 1.0 : smoothstep(0.0, 1.0, 0.5 + 0.5 * (sd - d) / max(s, 1e-5));
			float corr = s * h * (1.0 - h);
			sd = mix(sd, d, h) - corr;
			corr /= 1.0 + 3.0 * s;
			sc = mix(sc, lnx_hash33(cell + off + vec3(7.31, 1.17, 3.53)), h) - corr;
			sp = mix(sp, pt, h) - corr;
		}
		dist = sd; col = sc; pos = cell + sp; radius = 0.0;
		return;
	}
	if (feature == 3) {
		// Distance to edge
		vec3 toClosest = vec3(0.0); float minD = 8.0;
		for (int z = -zr; z <= zr; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
			vec3 off = vec3(float(x), float(y), float(z));
			vec3 v = off + lnx_hash33(cell + off) * randomness - local;
			if (isFlat) v.z = 0.0;
			float d = dot(v, v);
			if (d < minD) { minD = d; toClosest = v; }
		}
		minD = 8.0;
		for (int z = -zr; z <= zr; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
			vec3 off = vec3(float(x), float(y), float(z));
			vec3 v = off + lnx_hash33(cell + off) * randomness - local;
			if (isFlat) v.z = 0.0;
			vec3 perp = v - toClosest;
			if (dot(perp, perp) > 0.0001) minD = min(minD, dot((toClosest + v) * 0.5, normalize(perp)));
		}
		dist = minD; col = vec3(0.0); pos = vec3(0.0); radius = 0.0;
		return;
	}
	for (int z = -zr; z <= zr; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
		vec3 off = vec3(float(x), float(y), float(z));
		vec3 pt = off + lnx_hash33(cell + off) * randomness;
		if (isFlat) pt.z = 0.0;
		float d = lnx_vdist(pt - local, metric, exponent);
		if (d < d1) { d2 = d1; p2 = p1; d1 = d; p1 = pt; c1 = cell + off; }
		else if (d < d2) { d2 = d; p2 = pt; }
	}
	if (feature == 1) { dist = d2; col = lnx_hash33(cell + p2 + vec3(7.31, 1.17, 3.53)); pos = cell + p2; }
	else { dist = d1; col = lnx_hash33(c1 + vec3(7.31, 1.17, 3.53)); pos = cell + p1; }
	radius = 0.5 * distance(p1, p2);
}

void lnx_voronoi4(vec3 p, float w, int dims, float scale, float detail, float roughness, float lacunarity, float smoothness, float exponent,
                  float randomness, int feature, int metric, bool normalizeOut,
                  out float dist, out vec3 col, out vec3 pos, out float wout, out float radius) {
	if (dims == 1) p = vec3(w, 0.0, 0.0);
	else if (dims == 4) p += vec3(w * 0.731, w * 1.379, w * 0.537);
	bool isFlat = dims <= 2;
	if (isFlat) p.z = 0.0;
	p *= scale;
	float d0; vec3 col0, pos0; float r0;
	lnx_voronoi_cell(p, randomness, feature, metric, exponent, smoothness, isFlat, d0, col0, pos0, r0);
	dist = d0; col = col0; pos = pos0 / max(scale, 1e-5); radius = r0; wout = w;
	detail = clamp(detail, 0.0, 15.0);
	if (detail > 0.0 && feature <= 2) {
		float amp = 1.0, maxAmp = 1.0, fscale = lacunarity;
		float sumD = d0; vec3 sumC = col0;
		for (int i = 1; i <= 15; i++) {
			if (float(i) > detail) break;
			amp *= roughness;
			float d; vec3 c, ps; float r;
			lnx_voronoi_cell(p * fscale, randomness, feature, metric, exponent, smoothness, isFlat, d, c, ps, r);
			sumD += d * amp; sumC += c * amp; maxAmp += amp; fscale *= lacunarity;
		}
		dist = normalizeOut ? sumD / maxAmp : sumD / maxAmp * 1.0;
		col = sumC / maxAmp;
	}
	if (normalizeOut && feature != 3) dist = clamp(dist / (feature == 1 ? 1.5 : 1.0), 0.0, 1.0);
}


// ---- Wave (Blender 4.x) ----
float lnx_wave4(vec3 p, float scale, float distortion, float detail, float detailScale, float detailRough, float phase, int type, int dir, int profile) {
	p = (p * scale + 0.000001) * 0.999999;
	float n;
	if (type == 0) {
		if (dir == 0) n = p.x * 20.0; else if (dir == 1) n = p.y * 20.0; else if (dir == 2) n = p.z * 20.0; else n = (p.x + p.y + p.z) * 10.0;
	}
	else {
		vec3 rp = p;
		if (dir == 0) rp *= vec3(0.0, 1.0, 1.0); else if (dir == 1) rp *= vec3(1.0, 0.0, 1.0); else if (dir == 2) rp *= vec3(1.0, 1.0, 0.0);
		n = length(rp) * 20.0;
	}
	n += phase;
	if (distortion != 0.0) n += distortion * (lnx_fbm(p * detailScale, detail, detailRough) * 2.0 - 1.0);
	if (profile == 0) return 0.5 + 0.5 * sin(n - 1.5707963);
	n /= 6.2831853;
	if (profile == 1) return n - floor(n);
	return abs(n - floor(n + 0.5)) * 2.0;
}

float lnx_gradient4(vec3 p, int type) {
	float r;
	if (type == 0) r = p.x;
	else if (type == 1) { r = max(p.x, 0.0); r *= r; }
	else if (type == 2) { r = clamp(p.x, 0.0, 1.0); float t = r * r; r = 3.0 * t - 2.0 * t * r; }
	else if (type == 3) r = (p.x + p.y) * 0.5;
	else if (type == 4) r = max(0.999999 - length(p), 0.0);
	else if (type == 5) { r = max(0.999999 - length(p), 0.0); r *= r; }
	else r = atan(p.y, p.x) / 6.2831853 + 0.5;
	return clamp(r, 0.0, 1.0);
}

// ---- Brick (Blender) ----
float lnx_brick_noise(uint n) {
	n = (n + 1013u) & 0x7fffffffu;
	n = (n >> 13u) ^ n;
	uint nn = (n * (n * n * 60493u + 19990303u) + 1376312589u) & 0x7fffffffu;
	return 0.5 * (float(nn) / 1073741824.0);
}
vec2 lnx_brick(vec3 p, float mortarSize, float mortarSmooth, float bias, float brickWidth, float rowHeight,
               float offsetAmount, int offsetFreq, float squashAmount, int squashFreq) {
	int rownum = int(floor(p.y / rowHeight));
	float offset = 0.0;
	if (offsetFreq != 0 && squashFreq != 0) {
		brickWidth *= ((rownum % squashFreq) != 0) ? 1.0 : squashAmount;
		offset = ((rownum % offsetFreq) != 0) ? 0.0 : (brickWidth * offsetAmount);
	}
	int bricknum = int(floor((p.x + offset) / brickWidth));
	float x = (p.x + offset) - brickWidth * float(bricknum);
	float y = p.y - rowHeight * float(rownum);
	float tint = clamp(lnx_brick_noise(uint((rownum << 16) + (bricknum & 0xFFFF))) + bias, 0.0, 1.0);
	float minDist = min(min(x, y), min(brickWidth - x, rowHeight - y));
	if (minDist >= mortarSize) return vec2(tint, 0.0);
	if (mortarSmooth == 0.0) return vec2(tint, 1.0);
	minDist = 1.0 - minDist / mortarSize;
	return vec2(tint, smoothstep(0.0, mortarSmooth, minDist));
}

// ---- Magic (Blender) ----
vec4 lnx_magic(vec3 p, float scale, float distortion, int depth) {
	p = mod(p * scale, 6.28318530718);
	float x = sin((p.x + p.y + p.z) * 5.0);
	float y = cos((-p.x + p.y - p.z) * 5.0);
	float z = -cos((-p.x - p.y + p.z) * 5.0);
	if (depth > 0) { x *= distortion; y *= distortion; z *= distortion; y = -cos(x - y + z); y *= distortion;
	if (depth > 1) { x = cos(x - y - z); x *= distortion;
	if (depth > 2) { z = sin(-x - y - z); z *= distortion;
	if (depth > 3) { x = -cos(-x + y - z); x *= distortion;
	if (depth > 4) { y = -sin(-x + y + z); y *= distortion;
	if (depth > 5) { y = -cos(-x + y + z); y *= distortion;
	if (depth > 6) { x = cos(x + y + z); x *= distortion;
	if (depth > 7) { z = sin(x + y - z); z *= distortion;
	if (depth > 8) { x = -cos(-x - y + z); x *= distortion;
	if (depth > 9) { y = -sin(x - y + z); y *= distortion; } } } } } } } } } }
	if (distortion != 0.0) { distortion *= 2.0; x /= distortion; y /= distortion; z /= distortion; }
	vec3 c = vec3(0.5 - x, 0.5 - y, 0.5 - z);
	return vec4(c, (c.x + c.y + c.z) / 3.0);
}

// ---- Gabor (sparse convolution approximation) ----
vec3 lnx_gabor(vec3 p, float scale, float frequency, float anisotropy, vec3 orientation, bool is3D) {
	p *= scale;
	if (!is3D) p.z = 0.0;
	vec3 cell = floor(p);
	float re = 0.0, im = 0.0;
	int zr = is3D ? 1 : 0;
	for (int z = -zr; z <= zr; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
		vec3 c = cell + vec3(float(x), float(y), float(z));
		for (int k = 0; k < 2; k++) {
			vec3 h = lnx_hash33(c + vec3(float(k) * 17.3, 3.1, 7.7));
			vec3 center = c + h;
			if (!is3D) center.z = 0.0;
			vec3 d = p - center;
			float g = exp(-3.14159265 * dot(d, d));
			vec3 rnd = normalize(lnx_hash33(c + vec3(5.3, float(k), 1.9)) * 2.0 - 1.0);
			if (!is3D) rnd.z = 0.0;
			vec3 dir = normalize(mix(rnd, normalize(orientation), clamp(anisotropy, 0.0, 1.0)) + vec3(1e-5));
			float ph = 6.28318530718 * frequency * dot(d, dir);
			float weight = h.z * 2.0 - 1.0;
			re += weight * g * cos(ph);
			im += weight * g * sin(ph);
		}
	}
	float intensity = sqrt(re * re + im * im);
	return vec3(clamp(re * 0.5 + 0.5, 0.0, 1.0), atan(im, re) / 6.28318530718 + 0.5, intensity);
}

// ---- Sky (Nishita-like analytic approximation) ----
vec3 lnx_sky(vec3 dir, float sunSize, float sunIntensity, float elevation, float rotation, float air, float dust, float ozone, bool disc) {
	dir = normalize(dir);
	float el = radians(elevation), rot = radians(rotation);
	vec3 sun = normalize(vec3(cos(el) * sin(rot), sin(el), cos(el) * cos(rot)));
	float h = max(dir.y, 0.0);
	vec3 zenith = vec3(0.10, 0.28, 0.75) * (0.6 + 0.4 * air) * mix(vec3(1.0), vec3(0.85, 0.9, 1.0), clamp(ozone * 0.5, 0.0, 1.0));
	vec3 horizon = vec3(0.75, 0.85, 1.0) * (1.0 + dust * 0.08);
	vec3 col = mix(horizon, zenith, pow(h, 0.45));
	float sd = max(dot(dir, sun), 0.0);
	col += vec3(1.0, 0.75, 0.5) * pow(sd, 8.0) * 0.35 * dust;
	col *= clamp(sun.y * 2.5 + 0.35, 0.03, 1.0);
	if (sun.y < 0.2) col = mix(col, col * vec3(1.0, 0.55, 0.35), clamp(1.0 - sun.y * 5.0, 0.0, 1.0) * 0.6);
	if (dir.y < 0.0) col = mix(col, vec3(0.08, 0.07, 0.06), clamp(-dir.y * 6.0, 0.0, 1.0));
	if (disc && dot(dir, sun) > cos(radians(max(sunSize, 0.05)) * 0.5)) col += vec3(1.0, 0.95, 0.85) * 20.0;
	return col * sunIntensity;
}

// Equirectangular / mirror ball lookup (engine is Y-up, Blender is Z-up)
vec2 lnx_env_uv(vec3 d, int projection) {
	d = normalize(d);
	vec3 b = vec3(d.x, -d.z, d.y);
	if (projection == 1) {
		b.y -= 1.0;
		float div = 2.0 * sqrt(max(-0.5 * b.y, 0.0));
		if (div > 0.0) b /= div;
		return vec2(0.5 * (b.x + 1.0), 0.5 * (b.z + 1.0));
	}
	return vec2(-atan(b.y, b.x) / 6.28318530718 + 0.5, atan(b.z, length(b.xy)) / 3.14159265359 + 0.5);
}

// ---- Converters ----
vec3 lnx_blackbody(float t) {
	t = clamp(t, 800.0, 12000.0) / 100.0;
	vec3 c;
	c.r = t <= 66.0 ? 1.0 : clamp(1.29293618606 * pow(t - 60.0, -0.1332047592), 0.0, 1.0);
	c.g = t <= 66.0 ? clamp(0.39008157876 * log(t) - 0.63184144378, 0.0, 1.0) : clamp(1.12989086089 * pow(t - 60.0, -0.0755148492), 0.0, 1.0);
	c.b = t >= 66.0 ? 1.0 : (t <= 19.0 ? 0.0 : clamp(0.54320678911 * log(t - 10.0) - 1.19625408914, 0.0, 1.0));
	return lnx_srgb_to_linear(c);
}

vec3 lnx_wavelength(float w) {
	vec3 c;
	if (w < 440.0) c = vec3(-(w - 440.0) / 60.0, 0.0, 1.0);
	else if (w < 490.0) c = vec3(0.0, (w - 440.0) / 50.0, 1.0);
	else if (w < 510.0) c = vec3(0.0, 1.0, -(w - 510.0) / 20.0);
	else if (w < 580.0) c = vec3((w - 510.0) / 70.0, 1.0, 0.0);
	else if (w < 645.0) c = vec3(1.0, -(w - 645.0) / 65.0, 0.0);
	else c = vec3(1.0, 0.0, 0.0);
	float f = w < 420.0 ? 0.3 + 0.7 * (w - 380.0) / 40.0 : (w > 700.0 ? 0.3 + 0.7 * (780.0 - w) / 80.0 : 1.0);
	return lnx_srgb_to_linear(clamp(c * f, 0.0, 1.0));
}

// Monotone cubic curve segment: a/b = (x, y, tangent, 0)
float lnx_hermite(vec4 a, vec4 b, float x) {
	float h = max(b.x - a.x, 1e-6);
	float t = clamp((x - a.x) / h, 0.0, 1.0);
	float t2 = t * t, t3 = t2 * t;
	return (2.0 * t3 - 3.0 * t2 + 1.0) * a.y + (t3 - 2.0 * t2 + t) * h * a.z + (-2.0 * t3 + 3.0 * t2) * b.y + (t3 - t2) * h * b.z;
}

vec3 lnx_rotate_axis(vec3 v, vec3 axis, float angle) {
	axis = length(axis) > 0.0 ? normalize(axis) : vec3(0.0, 0.0, 1.0);
	float c = cos(angle), s = sin(angle);
	return v * c + cross(axis, v) * s + axis * dot(axis, v) * (1.0 - c);
}
