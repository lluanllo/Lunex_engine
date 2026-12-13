// Fragment:
// The media of the scene: the World Volume (fog that thins above a height) and the local volumes (smoke,
// clouds, particle media: shared/local_volumes.glsl). They scatter the sun, the local lights and the
// environment, absorb and glow; the local volumes shadow the light that crosses them (themselves, the fog
// behind them). Marched at half resolution after the opaque lighting, then blurred and laid over the HDR
// image (transmittance as the premultiplied alpha).
// PP.Flags.x mode: 0 march, 1 blur along PP.B.zw (texels of the volume image), 2 apply (upsample)
// PP.A: steps, frame, -, 1 = depth holds GL z. PP.B.xy: texel of the volume image
// Set 1: tA = volume image (blur, apply), tDepth = scene depth

#include "../lib/frame.glsl"
#include "../lib/shading.glsl"

layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;   // march / blur: in-scattered light, mean transmittance. apply: (light, 1 - transmittance)
layout(set = 1, binding = 0) uniform sampler2D tNormalRough;
layout(set = 1, binding = 1) uniform sampler2D tA;
layout(set = 1, binding = 2) uniform sampler2D tDepth;
layout(set = 1, binding = 3) uniform sampler2D tB;
layout(push_constant) uniform Params { vec4 A; vec4 B; vec4 C; ivec4 Flags; mat4 Unused; } PP;

vec3 WorldAt(vec2 uv, float d) {
	float z = PP.A.w > 0.5 ? d * 2.0 - 1.0 : d;
	vec4 w = F.InvViewProj * vec4(uv * 2.0 - 1.0, z, 1.0);
	return w.xyz / w.w;
}
// Distance along the view axis (bilateral weights)
float ViewDepth(vec2 uv) { return -(F.View * vec4(WorldAt(uv, textureLod(tDepth, uv, 0.0).r), 1.0)).z; }

// Henyey-Greenstein: share of the light that turns by acos(c) (c = 1 keeps going forward)
float Phase(float c, float g) {
	float g2 = g * g;
	return (1.0 - g2) / (4.0 * PI * pow(max(1.0 + g2 - 2.0 * g * c, 1e-4), 1.5));
}

bool FogOn() { return F.VolAbsorb.w > 0.5; }
float FogDensity(vec3 p) { return min(exp(-F.VolHeight.y * (p.y - F.VolHeight.x)), 1.0); }

// Light arriving at p from the lights (with the phase toward the viewer along rd)
vec3 LightAt(vec3 p, vec3 rd, float g) {
	vec3 sum = vec3(0.0);
	uint firstLight;
	int lightCount = ClusterLights(p, firstLight);   // p is on the pixel's view ray: on screen
	for (int k = 0; k < lightCount; k++) {
		int i = ClusterLight(firstLight, k);
		Light l = L[i];
		int type = int(l.DirType.w);
		vec3 Ld;
		float att = 1.0, dist = 1e4;
		if (type == 0) {
			Ld = normalize(-l.DirType.xyz);
			if (i == F.Counts.z && F.ShadowParams.x > 0.5) att = SunShadowTap(p);
		}
		else {
			vec3 d = l.PosRange.xyz - p;
			dist = length(d);
			float range = max(l.PosRange.w, 1e-3);
			float x = dist / range;
			if (x >= 1.0) continue;
			Ld = d / max(dist, 1e-4);
			// Same falloff as the surfaces (emissive boxes taken as points at their center)
			att = clamp(1.0 - x * x * x * x, 0.0, 1.0);
			att = att * att / (dist * dist + 1e-4) / max(range * range * 0.01, 1.0);
			if (type == 2) {
				float k = clamp((dot(-Ld, normalize(l.DirType.xyz)) - l.Cone.y) / max(l.Cone.x - l.Cone.y, 1e-4), 0.0, 1.0);
				att *= k * k * (3.0 - 2.0 * k);
			}
			if (att > 1e-5 && l.Cone.z >= 0.0) att *= LocalShadowTap(int(l.Cone.z), type, p, l.PosRange.xyz);
		}
		if (att <= 1e-5) continue;
		att *= VolumeShadow(p, Ld, dist);
		sum += l.Color.rgb * l.Color.w * att * Phase(dot(rd, Ld), g);
	}
	return sum;
}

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
	// The environment seen from inside the media: its blurriest mip (the phase spreads it over every direction)
	vec3 ambient = Env(vec3(0.0, 1.0, 0.0), F.EnvParams.w);
	float steps = float(max(int(PP.A.x), 4));
	// Interleaved gradient noise, moved every frame (temporal anti-aliasing averages the steps)
	float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy + PP.A.y * 5.588238, vec2(0.06711056, 0.00583715))));
	vec3 light = vec3(0.0), T = vec3(1.0);
	float t = fog ? 0.0 : first;
	for (int it = 0; it < 160 && t < tEnd; it++) {
		// The step: inside a local volume a share of its span; in the fog shorter near the camera (bounds at
		// reach (i / steps)^2); never past the start of the next volume; nothing to march: on to it
		float dt = 1e30, next = 1e30;
		for (int i = 0; i < MAX_VOLUMES; i++) {
			if ((mask & (1u << uint(i))) == 0u) continue;
			if (t >= va[i] - 1e-4 && t < vb[i]) dt = min(dt, max((vb[i] - va[i]) / 48.0, 0.01));
			else if (va[i] > t) next = min(next, va[i]);
		}
		if (dt > 1e29) {
			if (fog && t < fogReach) dt = max(2.0 * sqrt(t * fogReach) / steps, fogReach / (steps * steps));
			else { t = next; continue; }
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
		vec3 S = sigmaS * (LightAt(p, rd, g) + sky) + glow;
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

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	if (PP.Flags.x == 0) oColor = March(uv);
	else if (PP.Flags.x == 1) oColor = Blur(uv);
	else oColor = Apply(uv);
}
