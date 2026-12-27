// Fragment:
// The media of the scene laid over the HDR image (transmittance as the premultiplied alpha): the World Volume
// (fog that thins above a height), read from its grid (lib/fog_grid.glsl), and the local volumes (smoke, clouds,
// particle media: shared/local_volumes.glsl), finer than the grid: marched at half resolution and blurred, with
// the fog in front, inside and behind. They scatter the sun, the local lights and the environment, absorb and
// glow; the local volumes shadow the light that crosses them (themselves, the fog behind them).
// PP.Flags.x mode: 0 march, 1 blur along PP.B.zw (texels of the volume image), 2 apply (upsample),
//   3 apply the fog alone (no local volumes: straight from the grid)
//   4 the cloud layer over the sky (volume/cloud_resolve.comp; tFog holds it: light, then distance in km), with its lightning
//   5 the sun, the moon and the stars (lib/stars.glsl, which says what the constants are then)
// PP.A: -, frame, -, 1 = depth holds GL z. PP.B.xy: texel of the volume image. PP.C: the fog grid (columns, rows,
// slices, pixels per column). Set 1: tA = volume image (blur, apply), tDepth = scene depth

#include "../lib/frame.glsl"
#include "../lib/shading.glsl"

layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;   // march / blur: in-scattered light, mean transmittance. apply: (light, 1 - transmittance)
layout(set = 1, binding = 0) uniform sampler2D tFogReach;
layout(set = 1, binding = 1) uniform sampler2D tA;
layout(set = 1, binding = 2) uniform sampler2D tDepth;
layout(set = 1, binding = 3) uniform sampler3D tFog;
layout(push_constant) uniform Params { vec4 A; vec4 B; vec4 C; ivec4 Flags; mat4 M; } PP;

#define FOG_GRID ivec4(PP.C)
#define FOG_GL_DEPTH (PP.A.w > 0.5)
#define FOG_READ
#include "../lib/fog_grid.glsl"
#include "../lib/air_light.glsl"
#include "../lib/stars.glsl"
#include "../lib/bolt.glsl"

// Distance along the view axis (bilateral weights)
float ViewDepth(vec2 uv) { return -(F.View * vec4(WorldAt(uv, textureLod(tDepth, uv, 0.0).r), 1.0)).z; }

vec4 March(vec2 uv) {
	float depth = textureLod(tDepth, uv, 0.0).r;
	vec3 start = WorldAt(uv, 0.0);
	vec3 rd = normalize(WorldAt(uv, 1.0) - start);
	float surface = depth < 1.0 ? length(WorldAt(uv, depth) - start) : 1e5;
	bool fog = FogOn();
	float fogReach = fog ? min(surface, F.VolEmission.w) : 0.0;
	// The local volumes in front of the surface
	float va[MAX_VOLUMES], vb[MAX_VOLUMES];
	uint mask = volumeCount() > 0 ? volumeSpans(start, rd, surface, va, vb) : 0u;
	if (!fog && mask == 0u) return vec4(0.0, 0.0, 0.0, 1.0);
	float first = 1e30, last = 0.0;
	for (int i = 0; i < MAX_VOLUMES; i++) if ((mask & (1u << uint(i))) != 0u) { first = min(first, va[i]); last = max(last, vb[i]); }
	float tEnd = max(fogReach, last);

	vec3 fogS = F.VolScatter.rgb, fogT = F.VolScatter.rgb + F.VolAbsorb.rgb;
	vec3 ambient = mask != 0u ? AirAmbient(start + rd * 0.5 * (first + last)) : vec3(0.0);
	// Interleaved gradient noise, moved every frame (temporal anti-aliasing averages the steps)
	float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy + PP.A.y * 5.588238, vec2(0.06711056, 0.00583715))));
	vec3 light = vec3(0.0), T = vec3(1.0);
	float t = fog ? 0.0 : first;
	for (int it = 0; it < 160 && t < tEnd; it++) {
		// The step: inside a local volume a share of its span; outside them the fog up to the next one, from the grid
		float dt = 1e30, next = 1e30;
		for (int i = 0; i < MAX_VOLUMES; i++) {
			if ((mask & (1u << uint(i))) == 0u) continue;
			if (t >= va[i] - 1e-4 && t < vb[i]) dt = min(dt, max((vb[i] - va[i]) / 48.0, 0.01));
			else if (va[i] > t) next = min(next, va[i]);
		}
		if (dt > 1e29) {
			float to = min(next, tEnd);
			if (fog && t < fogReach) {
				vec4 a = t > 0.0 ? FogTo(uv, t) : vec4(0.0, 0.0, 0.0, 1.0), b = FogTo(uv, min(to, fogReach));
				light += T * max(b.rgb - a.rgb, vec3(0.0)) / max(a.a, 1e-4);
				T *= min(b.a / max(a.a, 1e-4), 1.0);
			}
			t = to;
			continue;
		}
		dt = min(dt, min(next, tEnd) - t);
		if (dt <= 1e-5) { t += 1e-4; continue; }
		vec3 p = start + rd * (t + jitter * dt);
		vec3 sigmaS = vec3(0.0), sigmaT = vec3(0.0), glow = vec3(0.0);
		float g = 0.0, gw = 0.0, local = 0.0;
		if (fog && t < fogReach) {
			float rho = FogDensity(p);
			sigmaS += fogS * rho; sigmaT += fogT * rho; glow += F.VolEmission.rgb * rho;
			float w = (fogS.r + fogS.g + fogS.b) * rho + 1e-6;
			g += F.VolScatter.w * w; gw += w;
		}
		if (mask != 0u) {
			MediumPoint m = volumesAt(p, mask);
			if (m.density > 0.0) {
				sigmaS += m.scatter; sigmaT += vec3(m.density); glow += m.emission;
				float w = m.scatter.r + m.scatter.g + m.scatter.b + 1e-6;
				g += m.g * w; gw += w;
				local = m.density;
			}
		}
		t += dt;
		if (max(sigmaT.r, max(sigmaT.g, sigmaT.b)) < 1e-6) continue;
		g /= max(gw, 1e-6);
		// Inside a local volume the sky light comes through the medium above
		vec3 sky = local > 0.0 ? ambient * VolumeShadow(p, vec3(0.0, 1.0, 0.0), 1e3) : ambient;
		vec3 S = sigmaS * (LightAt(p, rd, g, vec3(0.0)) + sky) + glow;
		vec3 Ts = exp(-sigmaT * dt);
		// Energy-conserving step: the light scattered inside the step is dimmed by the step itself
		vec3 inside = mix(S * dt, (S - S * Ts) / max(sigmaT, vec3(1e-6)), greaterThan(sigmaT, vec3(1e-6)));
		light += T * inside;
		T *= Ts;
		if (max(T.r, max(T.g, T.b)) < 0.002) break;
	}
	return vec4(light, dot(T, vec3(1.0 / 3.0)));
}

// Blur of the half resolution image that keeps to the surfaces (depth weights)
vec4 Blur(vec2 uv) {
	const float w[3] = float[](0.375, 0.25, 0.0625);
	float center = ViewDepth(uv);
	vec4 sum = vec4(0.0);
	float wsum = 0.0;
	for (int k = -2; k <= 2; k++) {
		vec2 q = uv + PP.B.zw * PP.B.xy * float(k);
		float wd = w[abs(k)] * exp(-abs(ViewDepth(q) - center) / max(center * 0.03, 1e-3));
		sum += textureLod(tA, q, 0.0) * wd;
		wsum += wd;
	}
	return sum / max(wsum, 1e-5);
}

// Full resolution: the four volume texels around the pixel, weighted by how close their depth is
vec4 Apply(vec2 uv) {
	vec2 size = 1.0 / PP.B.xy;
	vec2 base = floor(uv * size - 0.5);
	vec2 f = uv * size - 0.5 - base;
	float center = ViewDepth(uv);
	vec4 sum = vec4(0.0);
	float wsum = 0.0;
	for (int y = 0; y <= 1; y++)
		for (int x = 0; x <= 1; x++) {
			vec2 q = (base + vec2(x, y) + 0.5) * PP.B.xy;
			float wb = (x == 1 ? f.x : 1.0 - f.x) * (y == 1 ? f.y : 1.0 - f.y);
			float wd = wb * exp(-abs(ViewDepth(q) - center) / max(center * 0.02, 1e-3)) + 1e-4 * wb;
			sum += textureLod(tA, q, 0.0) * wd;
			wsum += wd;
		}
	vec4 v = sum / max(wsum, 1e-5);
	return vec4(v.rgb, 1.0 - v.a);
}

// Full resolution: the fog between the viewer and the pixel's surface
vec4 ApplyFog(vec2 uv) {
	float depth = textureLod(tDepth, uv, 0.0).r;
	vec4 v = FogTo(uv, depth < 1.0 ? length(WorldAt(uv, depth) - WorldAt(uv, 0.0)) : 1e5);
	return vec4(v.rgb, 1.0 - v.a);
}

// The clouds, where nothing is in front of them
vec4 ApplyClouds(vec2 uv) {
	float depth = textureLod(tDepth, uv, 0.0).r;
	vec4 v = textureLod(tFog, vec3(uv, 0.25), 0.0);
	float seen = 1.0;
	if (depth < 1.0) {
		// (0: no cloud before the surface)
		float far = textureLod(tFog, vec3(uv, 0.75), 0.0).r * 1000.0;
		seen = far > 0.0 ? smoothstep(0.8, 1.2, length(WorldAt(uv, depth) - WorldAt(uv, 0.0)) / max(far, 1.0)) : 0.0;
	}
	vec4 clouds = vec4(v.rgb, 1.0 - v.a) * seen;
	if (F.Flash.r <= 0.0) return clouds;
	// The clouds lit from inside, and the bolt under them (over what is behind it, under what is in front)
	vec2 where = textureLod(tFog, vec3(uv, 0.75), 0.0).ra;
	clouds.rgb += F.Flash.rgb * where.y * seen;
	if (F.FlashFoot.w >= 0.0) {
		vec3 from = WorldAt(uv, 0.0), rd = normalize(WorldAt(uv, 1.0) - from);
		float far;
		float bolt = Bolt(from, rd, far);
		if (bolt > 0.0 && (depth >= 1.0 || length(WorldAt(uv, depth) - from) > far))
			clouds.rgb += F.Flash.rgb * bolt * (where.x > 0.0 && where.x * 1000.0 < far ? v.a : 1.0);
	}
	return clouds;
}

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	if (PP.Flags.x == 0) oColor = March(uv);
	else if (PP.Flags.x == 1) oColor = Blur(uv);
	else if (PP.Flags.x == 2) oColor = Apply(uv);
	else if (PP.Flags.x == 3) oColor = ApplyFog(uv);
	else if (PP.Flags.x == 4) oColor = ApplyClouds(uv);
	else oColor = textureLod(tDepth, uv, 0.0).r < 1.0 ? vec4(0.0) : SkyBodies(uv);
}
