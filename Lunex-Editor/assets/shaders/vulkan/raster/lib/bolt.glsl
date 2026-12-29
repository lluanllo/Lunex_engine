// The bolt of a lightning (F.FlashAt to F.FlashFoot, F.FlashFoot.w its seed): a jagged channel with branches, as the light it
// sends along a ray. Needs frame.glsl

float BoltHash(float n) { return fract(sin(n * 12.9898 + F.FlashFoot.w * 0.0137) * 43758.5453); }
float BoltKinks(float s, float times, float row) {
	float x = s * times, i = floor(x);
	return mix(BoltHash(i + row * 91.7), BoltHash(i + 1.0 + row * 91.7), x - i) * 2.0 - 1.0;
}
// Where a channel is at s (0..1): it leaves its line in straight stretches, large ones with small ones on them
vec3 BoltPoint(vec3 a, vec3 along, vec3 x, vec3 y, float len, float s, float row, float ends) {
	vec2 off = vec2(BoltKinks(s, 5.0, row), BoltKinks(s, 5.0, row + 1.0)) * 0.055 + vec2(BoltKinks(s, 13.0, row + 2.0), BoltKinks(s, 13.0, row + 3.0)) * 0.022
		+ vec2(BoltKinks(s, 37.0, row + 4.0), BoltKinks(s, 37.0, row + 5.0)) * 0.008;
	off *= smoothstep(0.0, 0.06, s) * mix(1.0, 1.0 - smoothstep(0.9, 1.0, s), ends);
	return a + along * s + (x * off.x + y * off.y) * len;
}
// Angle (as a tangent) between the ray and a stretch, and how far along the ray it is
float BoltAngle(vec3 o, vec3 rd, vec3 a, vec3 b, out float t) {
	vec3 u = b - a, w = a - o;
	float bb = dot(rd, u), cc = dot(u, u), d = dot(rd, w), e = dot(u, w), den = cc - bb * bb;
	float s = den > 1e-6 * cc ? clamp((d * bb - e) / den, 0.0, 1.0) : 0.0;
	vec3 q = w + u * s;
	t = dot(q, rd);
	return t > 1.0 ? length(q - rd * t) / t : 1e9;
}

float Bolt(vec3 origin, vec3 rd, out float far) {
	vec3 a = F.FlashAt.xyz, along = F.FlashFoot.xyz - a;
	float len = length(along);
	far = 1e9;
	if (len < 1.0) return 0.0;
	// (it does not leave its line by more than a branch)
	float t, line = BoltAngle(origin, rd, a, a + along, t);
	if (line * max(t, 1.0) > len * 0.45) return 0.0;
	vec3 d = along / len, x = normalize(cross(d, abs(d.x) < 0.9 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 0.0, 1.0))), y = cross(d, x);
	float pixel = 2.0 * F.Viewport.w / max(abs(F.Proj[1][1]), 1e-3), sum = 0.0;
	const int kTrunk = 48, kBranches = 6, kTwig = 9;
	float best = 1e9;
	vec3 from = a;
	for (int i = 1; i <= kTrunk; i++) {
		vec3 to = BoltPoint(a, along, x, y, len, float(i) / float(kTrunk), 0.0, 1.0);
		float at, angle = BoltAngle(origin, rd, from, to, at);
		if (angle < best) { best = angle; far = at; }
		from = to;
	}
	// The channel is a few meters of light at most, never under a pixel; around it the air glows
	float wide = max(2.5 / max(far, 1.0), pixel * 0.8);
	sum = 14.0 * (1.0 - smoothstep(wide * 0.5, wide * 1.2, best)) + 0.9 * pow(wide / (wide + best), 1.6);
	for (int k = 0; k < kBranches; k++) {
		float row = 20.0 + 10.0 * float(k), s = mix(0.12, 0.8, (float(k) + BoltHash(row + 0.3)) / float(kBranches)), turn = BoltHash(row + 1.3) * 6.2831853;
		float size = len * mix(0.1, 0.34, BoltHash(row + 2.3)) * (1.0 - 0.5 * s);
		vec3 start = BoltPoint(a, along, x, y, len, s, 0.0, 1.0), way = normalize(d + (x * cos(turn) + y * sin(turn)) * mix(0.5, 1.1, BoltHash(row + 3.3))) * size;
		float near = 1e9, where = 1e9, part = 0.0;
		from = start;
		for (int i = 1; i <= kTwig; i++) {
			vec3 to = BoltPoint(start, way, x, y, size, float(i) / float(kTwig), row, 0.0);
			float at, angle = BoltAngle(origin, rd, from, to, at);
			if (angle < near) { near = angle; where = at; part = float(i) / float(kTwig); }
			from = to;
		}
		float thin = max(1.2 / max(where, 1.0), pixel * 0.55);
		sum += 6.0 * (1.0 - part * 0.8) * (1.0 - smoothstep(thin * 0.5, thin * 1.2, near));
		if (near < best) { best = near; far = min(far, where); }
	}
	return sum;
}
