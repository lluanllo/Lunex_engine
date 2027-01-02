// Fragment:
// Fire and smoke of a gas domain along the ray of the pixel, up to what is behind (transmittance as the premultiplied
// alpha). The empty bricks are jumped over. tA = medium, tB = light that reaches it, tC = share of the sky

#include "../lib/frame.glsl"
#define GAS_BRICKS readonly
#include "gas_common.glsl"
#include "../lib/shading.glsl"
#include "../lib/air_light.glsl"

layout(location = 0) in vec3 vWorld;
layout(location = 0) out vec4 oColor;
layout(set = 1, binding = 10) uniform sampler2D tDepth;
layout(push_constant) uniform Params { ivec4 P; } PP;   // frame, 1 = depth holds GL z

vec3 At(vec2 uv, float d) {
	vec4 w = F.InvViewProj * vec4(uv * 2.0 - 1.0, PP.P.y != 0 ? d * 2.0 - 1.0 : d, 1.0);
	return w.xyz / w.w;
}

void main() {
	vec2 uv = gl_FragCoord.xy * F.Viewport.zw;
	vec3 eye = F.CamPos.xyz, away = vWorld - eye;
	if (F.Proj[3][3] > 0.5) {   // parallel rays, from well behind the camera
		away = -ViewDir(vWorld);
		eye = vWorld - away * (dot(vWorld - F.CamPos.xyz, away) + 500.0);
	}
	vec3 rd = normalize(away);
	float depth = texelFetch(tDepth, ivec2(gl_FragCoord.xy), 0).r;
	float surface = depth < 1.0 ? dot(At(uv, depth) - eye, rd) : 1e6;
	// In cells: distances along the ray stay in meters
	vec3 o = (D.ToGrid * vec4(eye, 1.0)).xyz, r = mat3(D.ToGrid) * rd;
	vec3 inv = 1.0 / (mix(vec3(-1.0), vec3(1.0), greaterThanEqual(r, vec3(0.0))) * max(abs(r), vec3(1e-6)));
	vec3 a = -o * inv, b = (vec3(D.Size.xyz) - o) * inv, near = min(a, b), far = max(a, b);
	float t = max(max(near.x, max(near.y, near.z)), 0.0), end = min(min(far.x, min(far.y, far.z)), surface);
	if (t >= end) discard;

	float dt = max(D.Step.y * 0.5 * D.Look.z, (end - t) / D.Look.w);
	float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy + float(PP.P.x & 63) * 5.588238, vec2(0.06711056, 0.00583715))));
	vec3 n = 1.0 / vec3(D.Size.xyz);
	vec3 sunLight = vec3(0.0);
	if (D.Sun.w >= 0.0) {
		Light l = L[int(D.Sun.w)];
		float c = dot(rd, -normalize(l.DirType.xyz));
		sunLight = l.Color.rgb * l.Color.w * mix(Phase(c, D.Look.y), 1.0 / (4.0 * kPi), 0.35);
	}
	vec3 ambient = AirAmbient(eye + rd * 0.5 * (t + end));
	vec3 light = vec3(0.0);
#ifdef LNX_STYLE_SMOKE
	vec3 burnt = vec3(0.0);   // its own part of it
	float first = -1.0;
#endif
	float T = 1.0;
	t += jitter * dt;
	const float side = float(kBrick) * 0.5;   // of a brick, in cells
	for (int i = 0; i < 1024 && t < end; i++) {
		vec3 g = o + r * t;
		ivec3 brick = clamp(ivec3(floor(g / side)), ivec3(0), BrickGrid() - 1);
		if (BrickAge(BrickOf(brick)) == 0u) {
			// To where the ray leaves it, by whole steps
			vec3 out_ = ((vec3(brick) + step(vec3(0.0), r)) * side - o) * inv;
			t += max(ceil((min(out_.x, min(out_.y, out_.z)) - t) / dt), 1.0) * dt;
			continue;
		}
		vec4 q = texture(tA, g * n);
		q.zw *= Fade(g);
		vec2 stops = Thickness(q);
		float sigma = stops.x + stops.y;
		vec3 fire = Emission(q);
		if (sigma > 1e-3 || fire.r > 1e-4) {
			vec4 l = texture(tB, g * n);
			vec4 sky = texture(tC, g * n);
			vec3 S = D.Smoke.rgb * sky.rgb * stops.x * (sunLight * l.w + ambient * sky.w + l.rgb) + fire;
			float through = exp(-sigma * dt);
			float seen = T * (sigma > 1e-3 ? (1.0 - through) / sigma : dt);
			light += S * seen;
#ifdef LNX_STYLE_SMOKE
			burnt += fire * seen;
			if (first < 0.0) first = t;
#endif
			T *= through;
			if (T < 0.004) { T = 0.0; break; }
		}
		t += dt;
	}
	// The front of a blast: a thin skin of mist, brighter where it is seen from the side
	for (int s = 0; s < D.Lists.y; s++) {
		vec4 power = D.Shocks[s].Power;
		if (power.w <= 0.0) continue;
		float R = D.Shocks[s].Middle.w, thick = max(power.y, D.Step.y);
		vec3 to = (D.ToWorld * vec4(D.Shocks[s].Middle.xyz, 1.0)).xyz - eye;
		float along = dot(to, rd), miss = sqrt(max(dot(to, to) - along * along, 0.0));
		float side = sqrt(max(R * R - miss * miss, 0.04 * thick * R)), edge = miss > R ? exp(-pow((miss - R) / (0.5 * thick), 2.0)) : 1.0;
		float crossings = (along - side > 0.0 && along - side < surface ? 1.0 : 0.0) + (along + side > 0.0 && along + side < surface ? 1.0 : 0.0);
		float seen = 1.0 - exp(-0.12 * power.w * edge * crossings * min(R / side, 8.0));
		light += T * seen * (sunLight + ambient);
		T *= 1.0 - seen;
	}
	if (T > 0.9995 && max(light.r, max(light.g, light.b)) < 1e-4) discard;
#ifdef LNX_STYLE_SMOKE
	// (a flame hides little of what is behind: here it counts as solid as it is bright)
	float own = dot(burnt, vec3(0.2126, 0.7152, 0.0722)), all = max(dot(light, vec3(0.2126, 0.7152, 0.0722)), 1e-5);
	float solid = max(1.0 - T, 1.0 - exp(-own));
	vec4 mine = LNX_STYLE_SMOKE(Smoke(eye + rd * max(first, 0.0), -rd, light / max(solid, 1e-4), solid, clamp(own / all, 0.0, 1.0), gl_FragCoord.xy * LnxValues[0].w));
	light = max(mine.rgb, vec3(0.0)) * clamp(mine.a, 0.0, 1.0);
	T = 1.0 - clamp(mine.a, 0.0, 1.0);
#endif
	oColor = vec4(min(light, vec3(6e4)), 1.0 - T);
}
