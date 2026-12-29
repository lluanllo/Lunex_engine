// The cloud layer (Volumes/CloudLayer): where it is along a ray and how dense it is at a point. Meters; heights over
// the ground, which curves away from the camera as the planet does.
// Needs frame.glsl. Shared by raster/volume/cloud_march.comp, cloud_shadow.comp and cloud_resolve.comp

layout(set = 1, binding = 0) uniform sampler3D uShape;
layout(set = 1, binding = 1) uniform sampler3D uDetail;
layout(set = 1, binding = 2) uniform sampler3D uWeather;
layout(set = 1, binding = 3) uniform sampler2D uDepth;
layout(set = 1, binding = 4) uniform sampler3D uTraced;    // two slices: light + transmittance; distance (km), sampled
layout(set = 1, binding = 5) uniform sampler3D uHistory;   // the same, of the last frame
layout(set = 1, binding = 6, rgba16f) uniform writeonly image3D uOut;
layout(set = 1, binding = 7) uniform sampler2D uPainted;   // CloudMap (Renderer/Sky/CloudWeather.h): r how much cloud, g how tall; 0.5 as the settings say
layout(push_constant) uniform CloudParams {
	vec4 Layer;      // base (world y), thickness, coverage, type
	vec4 Medium;     // extinction per meter, 1 / size of the shapes, 1 / size of the weather, fraying
	vec4 Look;       // rgb color, w cirrus
	vec4 Sun;        // xyz toward the sun, w distance (m) at which they fade into the sky
	vec4 SunLight;   // rgb, w ground (world y)
	vec4 Wind;       // xy offset (m), zw how far it moved since the last frame
	ivec4 Info;      // frame, 1 = depth holds GL z | 2 = the history can be used | frames the lightning has been the same << 8, steps of the view ray, of the light ray
	vec4 Shadow;     // the shadow map: xy its center (world xz), z its size. The march: rgb light lost at each scattering, w variation
} C;

const float kPlanetRadius = 6.36e6;

float Remap01(float v, float a, float b) { return clamp((v - a) / max(b - a, 1e-4), 0.0, 1.0); }

// How much of a cloud of this type there is at a height of the layer (0 bottom, 1 top)
float HeightShape(float h, float type) {
	float stratus = smoothstep(0.0, 0.05, h) * (1.0 - smoothstep(0.12, 0.25, h));
	float lumps = smoothstep(0.0, 0.12, h) * (1.0 - smoothstep(0.3, 0.55, h));
	float heaps = smoothstep(0.0, 0.12, h) * (1.0 - smoothstep(0.45, 1.0, h));
	return type < 0.5 ? mix(stratus, lumps, type * 2.0) : mix(lumps, heaps, type * 2.0 - 1.0);
}

// The clouds without their frayed edges
float CloudShape(vec3 p, float h) {
	if (h <= 0.0 || h >= 1.0) return 0.0;
	vec2 painted = vec2(0.5);
	if (F.CloudPainted.w > 0.5) {
		vec2 at = (p.xz - F.CloudPainted.xy) * F.CloudPainted.z + 0.5, border = min(at, 1.0 - at);
		float inside = smoothstep(0.0, 0.05, min(border.x, border.y));
		if (inside > 0.0) painted = mix(painted, textureLod(uPainted, at, 0.0).rg, inside);
		if (painted.r <= 0.01) return 0.0;
	}
	p.xz += C.Wind.xy;
	p.xz += vec2(0.95, 0.31) * h * h * C.Layer.y * 0.25;   // the wind is stronger above: they lean
	vec3 weather = textureLod(uWeather, vec3(p.xz * C.Medium.z, 0.5), 0.0).rgb;
	float from = 1.0 - C.Layer.z * 1.2;
	float cover = smoothstep(from, from + 0.5, weather.r);
	cover = painted.r < 0.5 ? cover * painted.r * 2.0 : mix(cover, 1.0, painted.r * 2.0 - 1.0);
	if (cover <= 0.01) return 0.0;
	float type = clamp(C.Layer.w + (weather.g - 0.5) * 0.35, 0.0, 1.0);
	type = painted.g < 0.5 ? type * painted.g * 2.0 : mix(type, 1.0, painted.g * 2.0 - 1.0);
	vec4 n = textureLod(uShape, p * C.Medium.y, 0.0);
	float shape = n.r + (n.b - 0.5) * 0.45 + (n.a - 0.5) * 0.2;   // lumps on lumps
	// Tall in the middle, low at the edges: round heads over a flat base
	// (the base hangs lower under the lumps)
	float hung = h + (n.b - 0.47) * 0.27 * (1.0 - smoothstep(0.1, 0.35, h));
	float there = cover * HeightShape(hung / mix(0.35, 1.0, cover), type);
	return Remap01(shape, 1.0 - there, 1.0) * smoothstep(0.0, 0.3, there);
}

// From how deep inside a cloud a point is to its density: hard, billowing heads above, softer wisps under them; thicker
// the higher (drops grow as they rise)
float Body(float d, float h) { return min(d * (1.0 + mix(8.0, 45.0, smoothstep(0.02, 0.2, h)) * d), 1.0) * mix(1.1, 2.6, smoothstep(0.0, 0.8, h)); }

float gCrease = 0.0;   // of the last density with its edges: how far into the folds between the heads the point is (0..1)

// Density at p (0..1), h its height in the layer. `fine`: 0 without the frayed edges but about as much, 1 with them,
// 2 with the small ones that are seen from near as well (a texture more each)
float CloudDensity(vec3 p, float h, int fine) {
	float d = CloudShape(p, h);
	if (d <= 0.0) return 0.0;
	if (fine == 0) return Body(max(d - 0.55 * C.Medium.w, 0.0), h);
	vec3 q = vec3(p.x + C.Wind.x, p.y, p.z + C.Wind.y) * C.Medium.y;
	// The air turns: the wisps are bent, the more the lower
	vec3 turn = textureLod(uDetail, q * 2.3 + 0.17, 0.0).gbr - 0.5;
	q += turn * mix(0.06, 0.012, clamp(h * 4.0, 0.0, 1.0));
	vec3 w = textureLod(uDetail, q * 7.0, 0.0).rgb;
	float heads = w.r * 0.5 + w.g * 0.32 + w.b * 0.18, small = heads;
	if (fine > 1) {
		vec3 v = textureLod(uDetail, q.zxy * 31.0 + 0.3, 0.0).rgb;
		small = v.r * 0.42 + v.g * 0.33 + v.b * 0.25;
	}
	// Cauliflower: heads on heads, narrow folds between them
	float fold = 1.0 - Remap01(heads, 0.36, 0.60), foldSmall = 1.0 - Remap01(small, 0.36, 0.60);   // (the range they really use)
	float bite = fold * 0.55 + foldSmall * 0.45;
	gCrease = bite;
	// The edge is eaten, the heart stays
	float edge = 1.0 - smoothstep(0.0, 0.75, d);
	return Body(max(d - bite * C.Medium.w * mix(0.4, 1.5, edge), 0.0), h);
}

// Height over the ground t meters along a ray from height c: c + b t + k t^2 (k: the curve of the planet)
struct RayHeight { float C, B, K; };
RayHeight HeightAlong(vec3 origin, vec3 rd) { return RayHeight(origin.y, rd.y, max(dot(rd.xz, rd.xz) / (2.0 * kPlanetRadius), 1e-12)); }
float HeightAt(RayHeight r, float t) { return r.C + r.B * t + r.K * t * t; }
// Where the ray is at height y: false when it never is
bool Crossings(RayHeight r, float y, out float near, out float far) {
	float c = r.C - y, disc = r.B * r.B - 4.0 * r.K * c;
	near = far = -1.0;
	if (disc < 0.0) return false;
	float q = -0.5 * (r.B + (r.B < 0.0 ? -1.0 : 1.0) * sqrt(disc));
	float t0 = q / r.K, t1 = abs(q) > 1e-9 ? c / q : 0.0;
	near = min(t0, t1); far = max(t0, t1);
	return true;
}
// Part of the ray inside the layer (its first one); false when it misses it, or the ground is in front
bool CloudSpan(RayHeight r, out float t0, out float t1) {
	float base = C.Layer.x, top = base + C.Layer.y, n, f, n2, f2;
	t0 = t1 = 0.0;
	if (r.C < base) {
		if (r.B < 0.0) {   // toward the ground, unless the camera is so high that the ray only skims it
			float lowest = r.C - r.B * r.B / (4.0 * r.K);
			if (lowest < min(C.SunLight.w, r.C) - 100.0) return false;
		}
		if (!Crossings(r, base, n, f)) return false;
		t0 = f;
		Crossings(r, top, n2, f2);
		t1 = f2;
	}
	else if (r.C <= top) {
		Crossings(r, top, n, f);
		t1 = f;
		if (r.B < 0.0 && Crossings(r, base, n2, f2) && n2 > 0.0) t1 = min(t1, n2);
	}
	else {
		if (r.B >= 0.0 || !Crossings(r, top, n, f)) return false;
		t0 = n; t1 = f;
		if (Crossings(r, base, n2, f2)) t1 = n2;
	}
	return t1 > t0;
}

vec3 CloudWorldAt(vec2 uv, float d) {
	float z = (C.Info.y & 1) != 0 ? d * 2.0 - 1.0 : d;
	vec4 w = F.InvViewProj * vec4(uv * 2.0 - 1.0, z, 1.0);
	return w.xyz / w.w;
}
// Ray of a pixel and, at depth d, how far its surface is. From the axes of the camera: two points of InvViewProj apart
// lose the direction when the camera is kilometers from the origin (steps of several pixels)
void CloudRay(vec2 uv, out vec3 origin, out vec3 rd) {
	if (F.Proj[3][3] != 0.0) {   // orthographic
		origin = CloudWorldAt(uv, 0.0);
		rd = normalize(CloudWorldAt(uv, 1.0) - origin);
		return;
	}
	vec2 ndc = uv * 2.0 - 1.0;
	origin = F.CamPos.xyz;
	rd = normalize(transpose(mat3(F.View)) * vec3((ndc + F.Proj[2].xy) / vec2(F.Proj[0][0], F.Proj[1][1]), -1.0));
}
float CloudSurface(vec2 uv, vec3 origin, vec3 rd, float d) {
	if (d >= 1.0) return 1e9;
	if (F.Proj[3][3] != 0.0) return length(CloudWorldAt(uv, d) - origin);
	float z = (C.Info.y & 1) != 0 ? d * 2.0 - 1.0 : d;
	float ahead = F.Proj[3][2] / (z + F.Proj[2][2]);
	return ahead / max(dot(rd, -vec3(F.View[0][2], F.View[1][2], F.View[2][2])), 1e-4);
}
