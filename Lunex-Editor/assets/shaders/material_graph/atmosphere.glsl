// The air of a planet like the Earth: how it scatters and stops the light of the sun and the moon (Rayleigh, dust,
// ozone; the light scattered more than once is an estimate). Kilometers. Renderer/Sky/DaySky has the same numbers.
// `air`: amounts of air, dust and ozone

const float LNX_AIR_GROUND = 6360.0, LNX_AIR_TOP = 6460.0;
const vec3 LNX_AIR_EYE = vec3(0.0, 6360.2, 0.0);

vec3 lnx_air_at(float h) { h = max(h, 0.0); return vec3(exp(-h / 8.0), exp(-h / 1.2), max(1.0 - abs(h - 25.0) / 15.0, 0.0)); }
vec3 lnx_air_extinction(vec3 amount) {
	return vec3(5.802, 13.558, 33.1) * 1e-3 * amount.x + vec3(4.44e-3) * amount.y + vec3(0.650, 1.881, 0.085) * 1e-3 * amount.z;
}
float lnx_air_exit(vec3 p, vec3 d) { float b = dot(p, d); return -b + sqrt(max(b * b - dot(p, p) + LNX_AIR_TOP * LNX_AIR_TOP, 0.0)); }

// Light left from p to space; nothing through the planet (with a soft edge)
vec3 lnx_air_transmittance(vec3 p, vec3 d, vec3 air, int steps) {
	float b = dot(p, d);
	float open = b < 0.0 ? smoothstep(-2.0, 2.0, length(p - d * b) - LNX_AIR_GROUND) : 1.0;
	if (open <= 0.0) return vec3(0.0);
	float end = lnx_air_exit(p, d);
	vec3 depth = vec3(0.0);
	for (int i = 0; i < steps; i++) {
		float a = float(i) / float(steps), c = float(i + 1) / float(steps);
		float t = 0.5 * (a * a + c * c) * end;
		depth += lnx_air_at(length(p + d * t) - LNX_AIR_GROUND) * (c * c - a * a) * end;
	}
	return exp(-lnx_air_extinction(depth * air)) * open;
}

// Light the air sends from `dir` to the eye for a sun of strength 1 toward `sun`; T: what is left of what is behind
vec3 lnx_air_scatter(vec3 dir, vec3 sun, vec3 air, float end, out vec3 T) {
	const int STEPS = 24;
	float c = dot(dir, sun);
	float rayleigh = 0.0596831 * (1.0 + c * c);
	const float g = 0.8;
	float mie = 0.0795775 * (1.0 - g * g) / pow(max(1.0 + g * g - 2.0 * g * c, 1e-4), 1.5);
	vec3 L = vec3(0.0);
	T = vec3(1.0);
	for (int i = 0; i < STEPS; i++) {
		float a = float(i) / float(STEPS), b = float(i + 1) / float(STEPS);
		float t = 0.5 * (a * a + b * b) * end, dt = (b * b - a * a) * end;
		vec3 p = LNX_AIR_EYE + dir * t;
		float r = length(p);
		vec3 amount = lnx_air_at(r - LNX_AIR_GROUND) * air;
		vec3 scatterR = vec3(5.802, 13.558, 33.1) * 1e-3 * amount.x;
		float scatterM = 3.996e-3 * amount.y;
		vec3 extinction = max(lnx_air_extinction(amount), vec3(1e-7));
		vec3 lit = lnx_air_transmittance(p, sun, air, 8);
		// Scattered several times: from everywhere, and still some after the sun is down
		float high = dot(p / r, sun);
		vec3 again = vec3(0.045, 0.065, 0.095) * pow(clamp((high + 0.13) / 0.75, 0.0, 1.0), 1.4);
		vec3 S = lit * (scatterR * rayleigh + scatterM * mie) + again * (scatterR + scatterM);
		vec3 step_ = exp(-extinction * dt);
		L += T * S * (1.0 - step_) / extinction;
		T *= step_;
	}
	return L;
}

// The sky of the day and the night, without the sun, the moon and the stars themselves (drawn sharp by the
// renderer). sun, moon: toward them, w their strength
vec3 lnx_day_sky(vec3 dir, vec4 sun, vec4 moon, vec3 air, vec3 ground, float night) {
	dir = normalize(dir);
	float b = dot(LNX_AIR_EYE, dir), k = b * b - dot(LNX_AIR_EYE, LNX_AIR_EYE) + LNX_AIR_GROUND * LNX_AIR_GROUND;
	bool down = b < 0.0 && k > 0.0;
	float end = down ? -b - sqrt(k) : lnx_air_exit(LNX_AIR_EYE, dir);
	vec3 T, L = lnx_air_scatter(dir, sun.xyz, air, end, T) * sun.w;
	if (moon.w > 1e-5) { vec3 T2; L += lnx_air_scatter(dir, moon.xyz, air, end, T2) * moon.w * vec3(0.62, 0.76, 1.0); }
	// The night is not black: light of the air itself and of everything far away
	vec3 dark = vec3(0.006, 0.010, 0.022) * night * (1.0 + 0.8 * pow(1.0 - clamp(abs(dir.y), 0.0, 1.0), 4.0));
	L += dark;
	if (down) {
		vec3 lit = lnx_air_transmittance(LNX_AIR_EYE, sun.xyz, air, 12) * max(sun.y, 0.0) * sun.w * 0.3183099
			+ vec3(0.055, 0.09, 0.16) * smoothstep(-0.12, 0.4, sun.y) * sun.w + dark;
		L += T * ground * lit;
	}
	return L;
}
