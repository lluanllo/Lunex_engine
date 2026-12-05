// Fragment:
// Screen-space global illumination (half resolution): trace -> temporal -> a-trous x2 -> apply
// PP.Flags.x mode, PP.A: radius, intensity, frame, 1 = depth holds GL z. PP.B.xy = texel of the GI image, z = a-trous step

#version 450
layout(set = 0, binding = 0) uniform FrameData {
	mat4 View; mat4 Proj; mat4 ViewProj; mat4 InvViewProj;
	vec4 CamPos; vec4 EnvParams; ivec4 Counts; mat4 LightViewProj;
	vec4 ShadowParams; vec4 OutlineColor; vec4 Viewport; vec4 Time;
} F;
layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;
layout(set = 1, binding = 0) uniform sampler2D tNormalRough;
layout(set = 1, binding = 1) uniform sampler2D tA;       // trace: albedo. temporal: trace. a-trous / apply: GI
layout(set = 1, binding = 2) uniform sampler2D tDepth;
layout(set = 1, binding = 3) uniform sampler2D tB;       // trace: scene color. temporal: history. apply: albedo
layout(push_constant) uniform Params { vec4 A; vec4 B; vec4 C; ivec4 Flags; mat4 PrevViewProj; } PP;

vec3 WorldAt(vec2 uv, float d) {
	float z = PP.A.w > 0.5 ? d * 2.0 - 1.0 : d;
	vec4 w = F.InvViewProj * vec4(uv * 2.0 - 1.0, z, 1.0);
	return w.xyz / w.w;
}
vec3 ViewAt(vec2 uv, float d) { return (F.View * vec4(WorldAt(uv, d), 1.0)).xyz; }
float LinearDepth(vec4 clip) { return F.Proj[3][3] > 0.5 ? clip.z * 100.0 : clip.w; }
uint gSeed;
float Rand() { gSeed = gSeed * 747796405u + 2891336453u; uint w = ((gSeed >> ((gSeed >> 28u) + 4u)) ^ gSeed) * 277803737u; return float((w >> 22u) ^ w) / 4294967295.0; }

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	float depth = textureLod(tDepth, uv, 0.0).r;
	vec4 nr = textureLod(tNormalRough, uv, 0.0);
	oColor = vec4(0.0);
	if (depth >= 1.0 || dot(nr.xyz, nr.xyz) < 0.01) return;
	vec3 N = normalize(nr.xyz);
	vec3 world = WorldAt(uv, depth);
	float linear = LinearDepth(F.ViewProj * vec4(world, 1.0));

	if (PP.Flags.x == 0) {
		vec3 P = (F.View * vec4(world, 1.0)).xyz;
		vec3 n = normalize(mat3(F.View) * N);
		vec3 up = abs(n.z) < 0.99 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
		vec3 tx = normalize(cross(up, n)), ty = cross(n, tx);
		uvec2 pix = uvec2(gl_FragCoord.xy);
		gSeed = pix.x * 1973u + pix.y * 9277u + uint(PP.A.z) * 26699u + 1u;
		Rand();
		const int STEPS = 14;
		vec3 sum = vec3(0.0);
		for (int r = 0; r < PP.Flags.y; r++) {
			float u1 = Rand(), u2 = Rand() * 6.2831853;
			float s = sqrt(u1);
			vec3 dir = normalize(tx * (cos(u2) * s) + ty * (sin(u2) * s) + n * sqrt(max(1.0 - u1, 0.0)));
			float jitter = Rand();
			vec3 origin = P + n * (0.01 + 0.002 * abs(P.z));
			float prevT = 0.0;
			for (int i = 0; i < STEPS; i++) {
				float k = (float(i) + jitter) / float(STEPS);
				float t = PP.A.x * k * k + 0.01;
				vec3 q = origin + dir * t;
				if (q.z > -0.02) break;
				vec4 c = F.Proj * vec4(q, 1.0);
				vec2 quv = c.xy / c.w * 0.5 + 0.5;
				if (any(lessThan(quv, vec2(0.0))) || any(greaterThan(quv, vec2(1.0)))) break;
				float d = textureLod(tDepth, quv, 0.0).r;
				if (d < 1.0) {
					float delta = ViewAt(quv, d).z - q.z;
					if (delta > 0.0 && delta < max(0.12, (t - prevT) * 1.5)) {
						vec3 hitN = textureLod(tNormalRough, quv, 0.0).xyz;
						if (dot(mat3(F.View) * hitN, dir) < 0.0) {
							vec4 hit = textureLod(tB, quv, 1.5);
							// Emission already lights the scene through area lights
							vec3 c3 = hit.rgb * (1.0 - clamp(hit.a, 0.0, 1.0));
							float lum = max(c3.r, max(c3.g, c3.b));
							vec2 edge = smoothstep(vec2(0.0), vec2(0.06), quv) * smoothstep(vec2(0.0), vec2(0.06), 1.0 - quv);
							sum += c3 * min(1.0, 4.0 / max(lum, 1e-3)) * (1.0 - smoothstep(0.7, 1.0, k)) * edge.x * edge.y;
						}
						break;
					}
				}
				prevT = t;
			}
		}
		oColor = vec4(sum / float(max(PP.Flags.y, 1)), linear);
	}
	else if (PP.Flags.x == 1) {
		vec3 now = textureLod(tA, uv, 0.0).rgb;
		vec4 prev = PP.PrevViewProj * vec4(world, 1.0);
		vec2 puv = prev.xy / prev.w * 0.5 + 0.5;
		float blend = 1.0;
		vec3 history = vec3(0.0);
		if (PP.Flags.z != 0 && prev.w > 0.0 && all(greaterThan(puv, vec2(0.0))) && all(lessThan(puv, vec2(1.0)))) {
			vec4 h = textureLod(tB, puv, 0.0);
			float expected = LinearDepth(prev);
			if (abs(h.a - expected) < 0.04 * abs(expected) + 0.05) { history = h.rgb; blend = 0.06; }
		}
		oColor = vec4(mix(history, now, blend), linear);
	}
	else if (PP.Flags.x == 2) {
		const float w1[3] = float[](0.375, 0.25, 0.0625);
		vec4 center = textureLod(tA, uv, 0.0);
		vec3 sum = vec3(0.0);
		float weight = 0.0;
		for (int y = -2; y <= 2; y++)
			for (int x = -2; x <= 2; x++) {
				vec2 suv = uv + vec2(x, y) * PP.B.xy * PP.B.z;
				vec4 s = textureLod(tA, suv, 0.0);
				vec3 sn = textureLod(tNormalRough, suv, 0.0).xyz;
				float w = w1[abs(x)] * w1[abs(y)];
				w *= pow(max(dot(sn, N), 0.0), 16.0);
				w *= exp(-abs(s.a - center.a) / (0.03 * abs(center.a) + 0.02));
				sum += s.rgb * w;
				weight += w;
			}
		oColor = vec4(weight > 1e-4 ? sum / weight : center.rgb, center.a);
	}
	else {
		// Upsample with depth weights, times the surface color
		vec3 sum = vec3(0.0);
		float weight = 0.0;
		for (int y = 0; y < 2; y++)
			for (int x = 0; x < 2; x++) {
				vec4 s = textureLod(tA, uv + (vec2(x, y) - 0.5) * PP.B.xy, 0.0);
				float w = exp(-abs(s.a - linear) / (0.02 * abs(linear) + 0.02)) + 1e-4;
				sum += s.rgb * w;
				weight += w;
			}
		vec4 albedo = textureLod(tB, uv, 0.0);
		oColor = vec4(sum / weight * albedo.rgb * (1.0 - albedo.a) * PP.A.y, 0.0);
	}
}
