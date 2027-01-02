// Fire and smoke of the gas domains (raster/gas) in the way of a path. What the camera sees straight is drawn over the
// image (raster/gas/draw.frag): here is what mirrors and the other surfaces see of it, and the light it keeps from them.
// The gas is that of the last frame
// Needs: common.glsl, bsdf.glsl (rnd4), medium.glsl (hgPhase)

struct TracedGas {   // some of DomainData (raster/gas/gas_common.glsl), and where its bricks are
	mat4 ToGrid;
	ivec4 Size;
	vec4 Step;
	ivec4 Counts;
	vec4 Smoke, Fire, Look, Sun;
	ivec4 Own, Lists;
	vec4 Ramp[5];
	uint64_t Bricks, Pad;
};
const int MAX_GAS = 8;
layout(set = 0, binding = 35, scalar) readonly buffer GasB { TracedGas GD[]; };
layout(set = 0, binding = 36) uniform sampler3D uGas[MAX_GAS * 3];   // of each one: medium, light, share of the sky
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer GasBricks { uint Head[12]; uint Age[]; };   // Age 0: nothing in it

int gGas = 0;
#define D GD[gGas]
#include "../../shared/gas_look.glsl"
#undef D

bool gasOn() { return F.SmokeInfo.w > 0.5; }

// The part of a ray inside of domain i, in cells: false when it misses it
bool gasSpan(int i, vec3 o, vec3 d, float tmax, out vec3 go, out vec3 gd, out vec3 inv, out float t, out float end) {
	go = (GD[i].ToGrid * vec4(o, 1.0)).xyz;
	gd = mat3(GD[i].ToGrid) * d;
	inv = 1.0 / (mix(vec3(-1.0), vec3(1.0), greaterThanEqual(gd, vec3(0.0))) * max(abs(gd), vec3(1e-6)));
	vec3 a = -go * inv, b = (vec3(GD[i].Size.xyz) - go) * inv, low = min(a, b), high = max(a, b);
	t = max(max(low.x, max(low.y, low.z)), 0.0);
	end = min(min(high.x, min(high.y, high.z)), tmax);
	return t < end;
}
const float GAS_BRICK = 4.0;   // side of a brick, in cells
bool gasEmpty(int i, vec3 g, out ivec3 brick) {
	ivec3 n = GD[i].Size.xyz * 2 / 8;
	brick = clamp(ivec3(floor(g / GAS_BRICK)), ivec3(0), n - 1);
	return GasBricks(GD[i].Bricks).Age[(brick.z * n.y + brick.y) * n.x + brick.x] == 0u;
}
float gasLeaves(ivec3 brick, vec3 go, vec3 gd, vec3 inv) {
	vec3 to = ((vec3(brick) + step(vec3(0.0), gd)) * GAS_BRICK - go) * inv;
	return min(to.x, min(to.y, to.z));
}

// Whether there is any gas on the way, for the passes that know nothing but surfaces
bool gasCrosses(vec3 o, vec3 d, float tmax) {
	for (int i = 0; i < int(F.SmokeInfo.w); i++) {
		vec3 go, gd, inv;
		float t, end;
		if (!gasSpan(i, o, d, tmax, go, gd, inv, t, end)) continue;
		float past = 1e-3 * GD[i].Step.y;
		for (int k = 0; k < 128 && t < end; k++) {
			ivec3 brick;
			if (!gasEmpty(i, go + gd * (t + past), brick)) return true;
			t = max(gasLeaves(brick, go, gd, inv), t + past);
		}
	}
	return false;
}

// Points of a segment: where the gas is seen in a mirror, and where it is only light among other light
const float GAS_SHARP = 40.0, GAS_BLURRED = 12.0;
// Share of the flames that a ray chosen with density `pdf` counts: rough surfaces get the fire as a light of the scene
float gasFire(float pdf) { return pdf <= 0.0 ? 1.0 : smoothstep(2.0, 20.0, pdf); }

// Light it gives and scatters toward o; T is what gets through. `fire`: share of the light of the flames of a domain
// whose fire is already a light of the scene
vec3 gasSegment(vec3 o, vec3 d, float tmax, float fire, float steps, out float T) {
	vec3 light = vec3(0.0);
	T = 1.0;
	for (int i = 0; i < int(F.SmokeInfo.w); i++) {
		vec3 go, gd, inv;
		float t, end;
		if (!gasSpan(i, o, d, tmax, go, gd, inv, t, end)) continue;
		gGas = i;
		float dt = max(GD[i].Step.y, (end - t) / steps), share = GD[i].Own.x >= 0 ? fire : 1.0;
		vec3 n = 1.0 / vec3(GD[i].Size.xyz), sun = vec3(0.0), sky = envSeen(vec3(0.0, 1.0, 0.0), max(F.Env.w - 1.0, 0.0)) * F.EnvDist.w;
		if (GD[i].Sun.w >= 0.0) {
			Light l = L[int(GD[i].Sun.w)];
			sun = l.Color.rgb * l.Color.w * mix(hgPhase(dot(d, -normalize(l.DirType.xyz)), GD[i].Look.y), 1.0 / (4.0 * PI), 0.35);
		}
		t += rnd4().x * dt;
		for (int k = 0; k < 160 && t < end; k++) {
			vec3 g = go + gd * t;
			ivec3 brick;
			if (gasEmpty(i, g, brick)) { t += max(ceil((gasLeaves(brick, go, gd, inv) - t) / dt), 1.0) * dt; continue; }
			vec4 q = textureLod(uGas[nonuniformEXT(i * 3)], g * n, 0.0);
			q.zw *= Fade(g);
			vec2 stops = Thickness(q);
			float sigma = stops.x + stops.y;
			vec3 flames = Emission(q) * share;
			if (sigma > 1e-3 || flames.r > 1e-4) {
				vec4 l = textureLod(uGas[nonuniformEXT(i * 3 + 1)], g * n, 0.0);
				vec4 open = textureLod(uGas[nonuniformEXT(i * 3 + 2)], g * n, 0.0);   // w share of the sky, xyz color of the smoke
				vec3 S = GD[i].Smoke.rgb * open.rgb * stops.x * (sun * l.w + sky * open.w + l.rgb) + flames;
				float through = exp(-sigma * dt);
				light += T * S * (sigma > 1e-3 ? (1.0 - through) / sigma : dt);
				T *= through;
				if (T < 0.004) { T = 0.0; return light; }
			}
			t += dt;
		}
	}
	return light;
}
