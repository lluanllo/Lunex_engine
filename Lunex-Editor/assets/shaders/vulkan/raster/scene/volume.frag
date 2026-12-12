// Fragment:
// World volume (the World Output's Volume input): fog that scatters the sun, the local lights and the
// environment, absorbs and glows, thinning above a height. Marched at half resolution after the opaque
// lighting, then blurred and laid over the HDR image (transmittance as the premultiplied alpha).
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

float Density(vec3 p) { return min(exp(-F.VolHeight.y * (p.y - F.VolHeight.x)), 1.0); }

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
		float att = 1.0;
		if (type == 0) {
			Ld = normalize(-l.DirType.xyz);
			if (i == F.Counts.z && F.ShadowParams.x > 0.5) att = SunShadowTap(p);
		}
		else {
			vec3 d = l.PosRange.xyz - p;
			float dist = length(d);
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
		sum += l.Color.rgb * l.Color.w * att * Phase(dot(rd, Ld), g);
	}
	return sum;
}

vec4 March(vec2 uv) {
	float depth = textureLod(tDepth, uv, 0.0).r;
	vec3 start = WorldAt(uv, 0.0);
	vec3 rd = normalize(WorldAt(uv, 1.0) - start);
	float reach = depth < 1.0 ? length(WorldAt(uv, depth) - start) : F.VolEmission.w;
	reach = min(reach, F.VolEmission.w);

	vec3 sigmaS = F.VolScatter.rgb, sigmaT = F.VolScatter.rgb + F.VolAbsorb.rgb;
	float g = F.VolScatter.w;
	// The environment seen from inside the fog: its blurriest mip (the phase spreads it over every direction)
	vec3 ambient = Env(vec3(0.0, 1.0, 0.0), F.EnvParams.w);
	int steps = max(int(PP.A.x), 4);
	// Interleaved gradient noise, moved every frame (temporal anti-aliasing averages the steps)
	float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy + PP.A.y * 5.588238, vec2(0.06711056, 0.00583715))));
	vec3 light = vec3(0.0), T = vec3(1.0);
	for (int i = 0; i < steps; i++) {
		// Steps shorter near the camera (bounds at reach * (i / steps)^2), sampled at a jittered point inside
		float u0 = float(i) / float(steps), u1 = float(i + 1) / float(steps);
		float t0 = reach * u0 * u0, t1 = reach * u1 * u1;
		float dt = t1 - t0;
		vec3 p = start + rd * mix(t0, t1, jitter);
		float rho = Density(p);
		if (rho < 1e-4) continue;
		vec3 ext = sigmaT * rho;
		vec3 S = sigmaS * rho * (LightAt(p, rd, g) + ambient) + F.VolEmission.rgb * rho;
		vec3 Ts = exp(-ext * dt);
		// Energy-conserving step: the light scattered inside the step is dimmed by the step itself
		vec3 inside = mix(S * dt, (S - S * Ts) / max(ext, vec3(1e-6)), greaterThan(ext, vec3(1e-6)));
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
