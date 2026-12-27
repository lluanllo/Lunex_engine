// Material graph library: Noise, Voronoi, wave, checker and gradient textures (first versions)

// Three random numbers of a cell. fract(sin(x) * 43758) with nothing left to the card: far from the origin its own sin()
// gave another number in each stage, and in each of the eight calls of a noise (cut cells, other patterns in the path
// tracer). `precise`: every compiler has to round the angle in the same places
vec3 lnx_hash33(vec3 p) {
	precise vec3 x = p.x * vec3(127.1, 269.5, 113.5);
	x = x + p.y * vec3(311.7, 183.3, 271.9);
	x = x + p.z * vec3(74.7, 246.1, 124.6);
	// To half a turn around 0, 2 pi in two pieces: the first one has few bits, so its products are exact
	precise vec3 turns = floor(x * 0.15915494 + 0.5);
	precise vec3 a = x - turns * 6.28125;
	a = a - turns * 0.0019353072;
	a = mix(a, sign(a) * 3.14159265 - a, greaterThan(abs(a), vec3(1.57079633)));
	vec3 s = a * a;
	s = a + a * s * (-0.16666667 + s * (0.0083333310 + s * (-0.00019840874 + s * (0.0000027525562 - s * 0.000000023889859))));
	return fract(s * 43758.5453123);
}

float lnx_gnoise(vec3 p) {
	vec3 i = floor(p);
	vec3 f = fract(p);
	vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
	float n000 = dot(lnx_hash33(i + vec3(0, 0, 0)) * 2.0 - 1.0, f - vec3(0, 0, 0));
	float n100 = dot(lnx_hash33(i + vec3(1, 0, 0)) * 2.0 - 1.0, f - vec3(1, 0, 0));
	float n010 = dot(lnx_hash33(i + vec3(0, 1, 0)) * 2.0 - 1.0, f - vec3(0, 1, 0));
	float n110 = dot(lnx_hash33(i + vec3(1, 1, 0)) * 2.0 - 1.0, f - vec3(1, 1, 0));
	float n001 = dot(lnx_hash33(i + vec3(0, 0, 1)) * 2.0 - 1.0, f - vec3(0, 0, 1));
	float n101 = dot(lnx_hash33(i + vec3(1, 0, 1)) * 2.0 - 1.0, f - vec3(1, 0, 1));
	float n011 = dot(lnx_hash33(i + vec3(0, 1, 1)) * 2.0 - 1.0, f - vec3(0, 1, 1));
	float n111 = dot(lnx_hash33(i + vec3(1, 1, 1)) * 2.0 - 1.0, f - vec3(1, 1, 1));
	return mix(mix(mix(n000, n100, u.x), mix(n010, n110, u.x), u.y),
	           mix(mix(n001, n101, u.x), mix(n011, n111, u.x), u.y), u.z) * 1.4;
}

float lnx_fbm(vec3 p, float detail, float roughness) {
	detail = clamp(detail, 0.0, 15.0);
	roughness = clamp(roughness, 0.0, 1.0);
	float fscale = 1.0, amp = 1.0, maxamp = 0.0, sum = 0.0;
	int n = int(detail);
	for (int i = 0; i <= 15; i++) {
		if (i > n) break;
		sum += lnx_gnoise(p * fscale) * amp;
		maxamp += amp;
		amp *= roughness;
		fscale *= 2.0;
	}
	float rmd = detail - floor(detail);
	if (rmd > 0.0) {
		float sum2 = sum + lnx_gnoise(p * fscale) * amp;
		return mix(sum / maxamp, sum2 / (maxamp + amp), rmd) * 0.5 + 0.5;
	}
	return (sum / maxamp) * 0.5 + 0.5;
}

vec4 lnx_noise_tex(vec3 p, float scale, float detail, float roughness, float distortion) {
	p *= scale;
	if (distortion != 0.0) {
		p += vec3(lnx_gnoise(p + vec3(13.5, 2.1, 7.7)), lnx_gnoise(p + vec3(-7.1, 3.3, 1.9)), lnx_gnoise(p + vec3(3.3, -9.2, 5.4))) * distortion;
	}
	float f = lnx_fbm(p, detail, roughness);
	vec3 c = vec3(f, lnx_fbm(p + vec3(5.2, 1.3, 7.7), detail, roughness), lnx_fbm(p + vec3(1.7, 9.2, 3.1), detail, roughness));
	return vec4(c, f);
}

void lnx_voronoi(vec3 p, float scale, float randomness, int feature, out float dist, out vec3 col, out vec3 pos) {
	p *= scale;
	vec3 cell = floor(p);
	vec3 local = p - cell;
	float d1 = 8.0, d2 = 8.0;
	vec3 best = vec3(0.0), bestCell = cell;
	for (int z = -1; z <= 1; z++)
	for (int y = -1; y <= 1; y++)
	for (int x = -1; x <= 1; x++) {
		vec3 off = vec3(float(x), float(y), float(z));
		vec3 pt = off + lnx_hash33(cell + off) * clamp(randomness, 0.0, 1.0);
		float d = distance(pt, local);
		if (d < d1) { d2 = d1; d1 = d; best = pt; bestCell = cell + off; }
		else if (d < d2) { d2 = d; }
	}
	dist = feature == 0 ? d1 : (feature == 1 ? d2 : (d2 - d1) * 0.5);
	col = lnx_hash33(bestCell + vec3(7.31, 1.17, 3.53));
	pos = (cell + best) / max(scale, 1e-5);
}

float lnx_wave(vec3 p, float scale, float distortion, float detail, float phase, int type, int profile) {
	p *= scale;
	float n = (type == 0) ? (p.x + p.y + p.z) * 10.0 : length(p) * 20.0;
	if (distortion != 0.0) n += distortion * (lnx_fbm(p, detail, 0.5) * 2.0 - 1.0);
	n += phase;
	if (profile == 0) return 0.5 + 0.5 * sin(n - 1.5707963);
	n /= 6.2831853;
	if (profile == 1) return n - floor(n);
	return abs(n - floor(n + 0.5)) * 2.0;
}

vec4 lnx_checker(vec3 p, vec4 c1, vec4 c2, float scale, out float fac) {
	p = (p * scale + 0.000001) * 0.999999;
	ivec3 ip = ivec3(floor(p));
	bool even = ((ip.x + ip.y + ip.z) & 1) == 0;
	fac = even ? 1.0 : 0.0;
	return even ? c1 : c2;
}

float lnx_gradient(vec3 p, int type) {
	float r;
	if (type == 0) r = p.x;
	else if (type == 1) { r = max(p.x, 0.0); r *= r; }
	else if (type == 2) { r = clamp(p.x, 0.0, 1.0); float t = r * r; r = 3.0 * t - 2.0 * t * r; }
	else if (type == 3) r = (p.x + p.y) * 0.5;
	else if (type == 4) r = max(0.999999 - length(p), 0.0);
	else r = atan(p.y, p.x) / 6.2831853 + 0.5;
	return clamp(r, 0.0, 1.0);
}
