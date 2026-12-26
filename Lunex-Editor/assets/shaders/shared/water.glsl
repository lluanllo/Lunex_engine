// How water looks, the same on every graphics API (Renderer/Water/WaterSurface.h: the data).
// WATER_VERTEX or WATER_FRAGMENT is defined before including it; a fragment shader defines the functions declared below.

struct WaterLook {
	vec4 Color;     // of what floats in it; w metres until nothing is seen through it
	vec4 Foam;      // color, amount
	vec4 Ripples;   // slope, size, speed, roughness
	vec4 More;      // seconds, refraction, metres of a cell across, reflections
	ivec4 Grid;     // vertices in a line, lines, 1 = tube 3 = river, entity
};
struct WaterVertex { vec4 Position; vec4 Flow; };   // world, foam; m/s across and along, metres along, depth

#ifdef WATER_VERTEX
// The corner of the sheet that a vertex of its triangles is (no index buffer)
ivec2 WaterCorner(int vertex, ivec4 grid) {
	const ivec2 kCorners[6] = ivec2[6](ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(1, 0), ivec2(1, 1), ivec2(0, 1));
	int cell = vertex / 6;
	return ivec2(cell % (grid.x - 1), cell / (grid.x - 1)) + kCorners[vertex % 6];
}
// Metres to the nearest end of a river, where it fades into what is there (`cell`: metres of one along it)
float WaterEnds(ivec2 corner, ivec4 grid, float cell) { return grid.z == 3 ? float(min(corner.y, grid.y - 1 - corner.y)) * cell : 1e3; }
#endif

#ifdef WATER_FRAGMENT

vec3 waterBehind(vec2 uv, float lod);   // the opaque scene, lit
vec4 waterGround(vec2 uv);              // where the opaque scene is in the world; w 0 = nothing there
vec2 waterProject(vec3 p);              // world -> uv of the image
float waterAway(vec3 p);                // distance in front of the camera plane
// A lit surface with the reflectance of water. mirror: the part of it that reflects the surroundings, weight: how much of
// them it reflects
vec3 waterLit(vec3 P, vec3 N, vec3 V, vec3 albedo, float roughness, out vec3 mirror, out vec3 weight);

float WaterHash(vec2 p) {
	vec3 q = fract(vec3(p.xyx) * 0.1031);
	q += dot(q, q.yzx + 33.33);
	return fract((q.x + q.y) * q.z);
}
// Smooth noise 0..1 and its slope
vec3 WaterNoise(vec2 p) {
	vec2 i = floor(p), f = fract(p);
	vec2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0), du = 30.0 * f * f * (f * (f - 2.0) + 1.0);
	float a = WaterHash(i), b = WaterHash(i + vec2(1.0, 0.0)), c = WaterHash(i + vec2(0.0, 1.0)), d = WaterHash(i + vec2(1.0, 1.0));
	float k = a - b - c + d;
	return vec3(a + (b - a) * u.x + (c - a) * u.y + k * u.x * u.y, du * (vec2(b - a, c - a) + k * u.yx));
}

// Small waves (slope across and along) and the pattern of the foam (z), at a place that moved with the water.
// footprint: metres of a pixel: what is smaller than it is left out
vec3 WaterDetail(vec2 at, float seconds, vec4 ripples, float footprint) {
	const vec2 kWay[4] = vec2[4](vec2(0.35, 0.94), vec2(-0.82, 0.57), vec2(0.71, -0.7), vec2(-0.3, -0.95));
	vec2 slope = vec2(0.0);
	float size = ripples.y;
	for (int i = 0; i < 4; i++) {
		float seen = 1.0 - smoothstep(0.2, 0.6, footprint / size);
		if (seen > 0.0) {
			// (each length at its own speed, as in water)
			vec2 p = at + kWay[i] * seconds * 0.4 * sqrt(size) * ripples.z;
			slope += WaterNoise(mat2(0.8, 0.6, -0.6, 0.8) * p / size + float(i) * 17.3).yz * mat2(0.8, 0.6, -0.6, 0.8) * seen * (i == 0 ? 0.8 : 1.0);
		}
		size *= 0.47;
	}
	vec2 q = at / 0.55 + slope * 0.05;
	float a = 1.0 - abs(WaterNoise(q).x * 2.0 - 1.0), b = 1.0 - abs(WaterNoise(q * 2.7 + 5.1).x * 2.0 - 1.0), c = WaterNoise(q * 7.9 + 1.7).x;
	return vec3(slope * 0.45 * ripples.x, a * 0.5 + b * 0.3 + c * 0.2);
}

// The detail carried by the current: two copies that go with it for a while and take turns, so that it never tears
vec3 WaterFlowing(vec2 at, vec2 flow, float seconds, vec4 ripples, float footprint) {
	if (dot(flow, flow) < 1e-6) return WaterDetail(at, seconds, ripples, footprint);
	// (the same everywhere: with one for each speed neighbours would end up in different turns)
	const float period = 1.1;
	vec3 sum = vec3(0.0);
	for (int i = 0; i < 2; i++) {
		float turn = seconds / period + float(i) * 0.5 + WaterNoise(at * 0.35).x;
		float phase = fract(turn), copy_ = floor(turn);
		sum += WaterDetail(at - flow * (phase - 0.5) * period + vec2(3.7, 9.1) * fract(copy_ * 0.618 + float(i) * 0.5) * 13.0, seconds, ripples, footprint) * (1.0 - abs(phase * 2.0 - 1.0));
	}
	return sum;
}

// What a mirror at P sees along R in the image: color and how sure it is
vec4 WaterReflect(vec3 P, vec3 R) {
	float t = 0.08, before = 0.0, start = waterAway(P);
	for (int i = 0; i < 28; i++) {
		vec3 p = P + R * t;
		float away = waterAway(p);
		if (away < 0.05) return vec4(0.0);
		vec2 uv = waterProject(p);
		if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return vec4(0.0);
		vec4 ground = waterGround(uv);
		float in_ = away - waterAway(ground.xyz);
		if (ground.w > 0.5 && in_ > 0.0) {
			if (in_ > (t - before) * 1.5 + 0.3) { before = t; t *= 1.28; continue; }   // it went behind something
			float a = before, b = t;
			for (int k = 0; k < 5; k++) {
				float m = 0.5 * (a + b);
				vec4 g = waterGround(waterProject(P + R * m));
				if (g.w > 0.5 && waterAway(P + R * m) > waterAway(g.xyz)) b = m; else a = m;
			}
			vec2 hit = waterProject(P + R * b);
			vec2 edge = smoothstep(vec2(0.0), vec2(0.12), hit) * smoothstep(vec2(0.0), vec2(0.12), 1.0 - hit);
			return vec4(waterBehind(hit, 0.0), edge.x * edge.y);
		}
		before = t;
		t *= 1.28;
	}
	return vec4(0.0);
}

struct WaterPoint {
	vec3 P, V;             // world, toward the eye
	vec3 Across, Along;    // the sheet, unit length
	vec2 At, Flow;         // metres across and along; m/s
	float Foam, Depth, Ends;
	vec2 UV;               // of the pixel
};

// Premultiplied by how much there is of it
vec4 ShadeWater(WaterLook look, WaterPoint w) {
	if (w.Depth < 0.0) discard;   // (out of the basin that holds it)
	bool tube = look.Grid.z == 1;
	vec3 up = normalize(cross(w.Across, w.Along)) * (tube ? -1.0 : 1.0);
	bool under = !tube && dot(up, w.V) < 0.0;
	float footprint = max(length(dFdx(w.At)), length(dFdy(w.At)));
	vec3 detail = WaterFlowing(w.At, w.Flow, look.More.x, look.Ripples, footprint);
	// Faster water is rougher; on the shore it calms down
	detail.xy *= clamp(0.6 + 0.4 * length(w.Flow), 0.6, 2.2) * (tube ? 0.5 : mix(0.25, 1.0, clamp(w.Depth * 3.0, 0.0, 1.0)));
	vec3 N = normalize(up - w.Across * detail.x - w.Along * detail.y);
	if (dot(N, w.V) < 0.0 && !under) N = normalize(N - w.V * (dot(N, w.V) - 0.02));

	vec3 straight = waterBehind(w.UV, 0.0);
	float here = waterAway(w.P);
	vec4 ground = waterGround(w.UV);
	if (under) {
		// From below: a window to what is out, and a mirror round it
		vec3 n = -N;
		float c = clamp(dot(n, w.V), 0.0, 1.0);
		float mirror = smoothstep(0.72, 0.6, c);   // (more than 48 degrees: nothing comes in)
		vec2 bent = clamp(w.UV + detail.xy * 0.06 * look.More.y, vec2(0.001), vec2(0.999));
		vec4 g = waterGround(bent);
		vec3 out_ = g.w < 0.5 || waterAway(g.xyz) > here ? waterBehind(bent, 0.0) : straight;
		vec3 m, k;
		vec3 inside = waterLit(w.P, vec3(0.0, 1.0, 0.0), vec3(0.0, 1.0, 0.0), look.Color.rgb, 1.0, m, k);
		return vec4(mix(out_, inside, mirror * 0.85) + look.Foam.rgb * clamp(w.Foam * look.Foam.w, 0.0, 1.0) * detail.z * 0.3, 1.0);
	}

	// ---- What is seen through it ----
	// It is not thicker than what its depth allows along the ray (something far below a fall is not in it)
	float most = max(w.Depth, 0.01) / max(abs(dot(up, w.V)), 0.12) + 0.05;
	float thick = ground.w > 0.5 ? min(distance(ground.xyz, w.P), most) : most;
	vec2 toImage = (waterProject(w.P + w.Across * 0.1) - w.UV) * detail.x + (waterProject(w.P + w.Along * 0.1) - w.UV) * detail.y;
	vec2 bent = clamp(w.UV - toImage * 10.0 * look.More.y * min(thick, 1.5) * 0.35, vec2(0.001), vec2(0.999));
	vec4 g = waterGround(bent);
	vec3 behind = straight;
	if (g.w < 0.5 || waterAway(g.xyz) > here) {
		behind = waterBehind(bent, 0.0);
		ground = g;
		thick = g.w > 0.5 ? min(distance(g.xyz, w.P), most) : most;
	}
	// Its own color goes through it further
	float strongest = max(max(look.Color.r, look.Color.g), max(look.Color.b, 1e-4));
	vec3 through = exp(-thick * 3.0 / look.Color.w * (1.3 - 0.8 * look.Color.rgb / strongest));

	// ---- Foam ----
	float amount = w.Foam * look.Foam.w;
	if (!tube) {
		float bottom = ground.w > 0.5 ? clamp(dot(w.P - ground.xyz, up), 0.0, most) : most;
		float shore = 1.0 - smoothstep(0.0, 0.12 + 0.05 * sin(look.More.x * 1.3 + w.At.x * 0.7 + w.At.y * 0.9), bottom);
		amount += shore * 0.55 * min(look.Foam.w, 1.5);
	}
	amount = 1.05 * (1.0 - exp(-amount * 1.25));   // (however much there is, it has holes)
	float soft = 0.18 + clamp(footprint * 0.8, 0.0, 0.6);
	float foam = smoothstep(0.95 - 0.75 * amount - soft, 0.95 - 0.75 * amount + soft, detail.z) * smoothstep(0.0, 0.2, amount);

	// ---- Light ----
	vec3 albedo = mix(look.Color.rgb * (1.0 - through), look.Foam.rgb * 0.75, foam);
	// (ripples too small for a pixel are roughness)
	float rough = mix(clamp(look.Ripples.w + look.Ripples.x * 0.25 * smoothstep(0.1, 1.0, footprint / look.Ripples.y), 0.02, 1.0), 0.9, foam);
	vec3 mirror, weight;
	vec3 color = waterLit(w.P, N, w.V, albedo, rough, mirror, weight);
	if (look.More.w > 0.0 && foam < 0.9) {
		vec3 R = reflect(-w.V, N);
		if (dot(R, up) < 0.02) R = normalize(R + up * (0.04 - dot(R, up)));
		vec4 seen = WaterReflect(w.P + up * 0.02, R);
		color += (seen.rgb * weight - mirror) * seen.a * look.More.w * (1.0 - foam);
	}
	float f = 0.02 + 0.98 * pow(1.0 - clamp(dot(N, w.V), 0.0, 1.0), 5.0);
	color += behind * through * (1.0 - f) * (1.0 - foam);
	// It ends without a line where the ground comes out
	float there = smoothstep(0.0, 1.5, w.Ends);
	return vec4(tube ? color : mix(straight, color, smoothstep(0.0, 0.03, thick)), 1.0) * there;
}

// The view from inside of it, over what is `away` metres from the eye: color, and how much it covers
vec4 WaterInside(WaterLook look, vec3 eye, vec3 ray, float away) {
	vec3 m, k;
	vec3 lit = waterLit(eye, vec3(0.0, 1.0, 0.0), vec3(0.0, 1.0, 0.0), look.Color.rgb, 1.0, m, k) - m;
	float cover = 1.0 - exp(-away * 2.5 / look.Color.w);
	return vec4(lit * (0.75 + 0.5 * clamp(ray.y, -1.0, 1.0)), cover);
}
#endif
