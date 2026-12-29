#version 450 core

/**
 * PostProcess - Screen Space Global Illumination (half resolution)
 *
 * u_Mode 0: trace cosine-weighted rays against the G-Buffer (one diffuse bounce)
 * u_Mode 1: temporal accumulation (reprojected history)
 * u_Mode 2: a-trous filter (depth / normal aware)
 * u_Mode 3: depth-aware upsample times the surface color (added onto the scene)
 */

#ifdef VERTEX

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec2 a_TexCoords;

layout(location = 0) out vec2 v_TexCoords;

void main() {
	v_TexCoords = a_TexCoords;
	gl_Position = vec4(a_Position, 1.0);
}

#elif defined(FRAGMENT)

layout(location = 0) out vec4 FragColor;
layout(location = 0) in vec2 v_TexCoords;

layout(binding = 0) uniform sampler2D u_A;                 // 0: scene color, 1: trace, 2/3: GI
layout(binding = 1) uniform sampler2D gNormalRoughness;
layout(binding = 2) uniform sampler2D gAlbedoMetallic;
layout(binding = 3) uniform sampler2D gPositionSpecular;
layout(binding = 4) uniform sampler2D gDepth;
layout(binding = 5) uniform sampler2D u_History;

layout(std140, binding = 0) uniform SSGIParams {
	mat4 u_View;
	mat4 u_Projection;
	mat4 u_PrevViewProj;
	vec4 u_Params;     // radius, intensity, frame, a-trous step
	vec4 u_Texel;      // GI texel xy
	int u_Mode;
	int u_Rays;
	int u_HistoryValid;
	int u_Pad;
};

float LinearDepth(vec4 clip) { return u_Projection[3][3] > 0.5 ? clip.z * 100.0 : clip.w; }
// Depth along the view of a depth buffer value (perspective and orthographic). The rays read it at every step
// instead of the position, which takes four times the memory
float ViewZ(float depth) {
	float ndc = depth * 2.0 - 1.0;
	return (ndc * u_Projection[3][3] - u_Projection[3][2]) / (u_Projection[2][2] - ndc * u_Projection[2][3]);
}

uint gSeed;
float Rand() { gSeed = gSeed * 747796405u + 2891336453u; uint w = ((gSeed >> ((gSeed >> 28u) + 4u)) ^ gSeed) * 277803737u; return float((w >> 22u) ^ w) / 4294967295.0; }

void main() {
	vec2 uv = v_TexCoords;
	FragColor = vec4(0.0);
	if (textureLod(gDepth, uv, 0.0).r >= 1.0) return;
	vec3 N = normalize(textureLod(gNormalRoughness, uv, 0.0).xyz * 2.0 - 1.0);
	vec3 world = textureLod(gPositionSpecular, uv, 0.0).xyz;
	vec3 P = (u_View * vec4(world, 1.0)).xyz;
	float linear = LinearDepth(u_Projection * vec4(P, 1.0));

	if (u_Mode == 0) {
		vec3 n = normalize(mat3(u_View) * N);
		vec3 up = abs(n.z) < 0.99 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
		vec3 tx = normalize(cross(up, n)), ty = cross(n, tx);
		uvec2 pix = uvec2(gl_FragCoord.xy);
		gSeed = pix.x * 1973u + pix.y * 9277u + uint(u_Params.z) * 26699u + 1u;
		Rand();
		const int STEPS = 14;
		vec3 sum = vec3(0.0);
		for (int r = 0; r < u_Rays; r++) {
			float u1 = Rand(), u2 = Rand() * 6.2831853;
			float s = sqrt(u1);
			vec3 dir = normalize(tx * (cos(u2) * s) + ty * (sin(u2) * s) + n * sqrt(max(1.0 - u1, 0.0)));
			float jitter = Rand();
			vec3 origin = P + n * (0.01 + 0.002 * abs(P.z));
			float prevT = 0.0;
			for (int i = 0; i < STEPS; i++) {
				float k = (float(i) + jitter) / float(STEPS);
				float t = u_Params.x * k * k + 0.01;
				vec3 q = origin + dir * t;
				if (q.z > -0.02) break;
				vec4 c = u_Projection * vec4(q, 1.0);
				vec2 quv = c.xy / c.w * 0.5 + 0.5;
				if (any(lessThan(quv, vec2(0.0))) || any(greaterThan(quv, vec2(1.0)))) break;
				float sceneDepth = textureLod(gDepth, quv, 0.0).r;
				if (sceneDepth < 1.0) {
					float delta = ViewZ(sceneDepth) - q.z;
					if (delta > 0.0 && delta < max(0.12, (t - prevT) * 1.5)) {
						vec3 hitN = textureLod(gNormalRoughness, quv, 0.0).xyz * 2.0 - 1.0;
						if (dot(mat3(u_View) * hitN, dir) < 0.0) {
							vec4 hit = textureLod(u_A, quv, 0.0);
							// Emission already lights the scene through area lights (alpha = emitted part)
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
		FragColor = vec4(sum / float(max(u_Rays, 1)), linear);
	}
	else if (u_Mode == 1) {
		vec3 now = textureLod(u_A, uv, 0.0).rgb;
		vec4 prev = u_PrevViewProj * vec4(world, 1.0);
		vec2 puv = prev.xy / prev.w * 0.5 + 0.5;
		float blend = 1.0;
		vec3 history = vec3(0.0);
		if (u_HistoryValid != 0 && prev.w > 0.0 && all(greaterThan(puv, vec2(0.0))) && all(lessThan(puv, vec2(1.0)))) {
			vec4 h = textureLod(u_History, puv, 0.0);
			float expected = LinearDepth(prev);
			if (abs(h.a - expected) < 0.04 * abs(expected) + 0.05) { history = h.rgb; blend = 0.06; }
		}
		FragColor = vec4(mix(history, now, blend), linear);
	}
	else if (u_Mode == 2) {
		const float w1[3] = float[](0.375, 0.25, 0.0625);
		vec4 center = textureLod(u_A, uv, 0.0);
		vec3 sum = vec3(0.0);
		float weight = 0.0;
		for (int y = -2; y <= 2; y++)
			for (int x = -2; x <= 2; x++) {
				vec2 suv = uv + vec2(x, y) * u_Texel.xy * u_Params.w;
				vec4 s = textureLod(u_A, suv, 0.0);
				vec3 sn = textureLod(gNormalRoughness, suv, 0.0).xyz * 2.0 - 1.0;
				float w = w1[abs(x)] * w1[abs(y)];
				w *= pow(max(dot(sn, N), 0.0), 16.0);
				w *= exp(-abs(s.a - center.a) / (0.03 * abs(center.a) + 0.02));
				sum += s.rgb * w;
				weight += w;
			}
		FragColor = vec4(weight > 1e-4 ? sum / weight : center.rgb, center.a);
	}
	else {
		vec3 sum = vec3(0.0);
		float weight = 0.0;
		for (int y = 0; y < 2; y++)
			for (int x = 0; x < 2; x++) {
				vec4 s = textureLod(u_A, uv + (vec2(x, y) - 0.5) * u_Texel.xy, 0.0);
				float w = exp(-abs(s.a - linear) / (0.02 * abs(linear) + 0.02)) + 1e-4;
				sum += s.rgb * w;
				weight += w;
			}
		vec4 albedo = textureLod(gAlbedoMetallic, uv, 0.0);
		FragColor = vec4(sum / weight * albedo.rgb * (1.0 - albedo.a) * u_Params.y, 0.0);
	}
}

#endif
