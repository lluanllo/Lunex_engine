// Fragment:
// Ambient occlusion of the G-buffer (screen space, before the lighting pass reads it): how much of the
// hemisphere above each pixel the surfaces around it hide. Estimate (Alchemy AO: a spiral of samples
// within a world radius, rotated per pixel), then two blur passes that keep to the surface (depth and
// normal weights). PP.Flags.x mode: 0 estimate, 1 blur along PP.B.xy (texels)
// PP.A: radius (world), intensity, frame, 1 = depth holds GL z

#version 450
layout(set = 0, binding = 0) uniform FrameData {
	mat4 View; mat4 Proj; mat4 ViewProj; mat4 InvViewProj;
	vec4 CamPos; vec4 EnvParams; ivec4 Counts; mat4 LightViewProj;
	vec4 ShadowParams; vec4 OutlineColor; vec4 Viewport; vec4 Time;
} F;
layout(location = 0) in vec2 vNDC;
layout(location = 0) out float oOcclusion;
layout(set = 1, binding = 0) uniform sampler2D tNormalRough;
layout(set = 1, binding = 1) uniform sampler2D tOcclusion;   // blur: the occlusion so far
layout(set = 1, binding = 2) uniform sampler2D tDepth;
layout(set = 1, binding = 3) uniform sampler2D tUnused;
layout(push_constant) uniform Params { vec4 A; vec4 B; vec4 C; ivec4 Flags; mat4 PrevViewProj; } PP;

const int SAMPLES = 12;
const float TURNS = 7.0;   // of the spiral (prime to SAMPLES: the samples do not line up)

vec3 ViewAt(vec2 uv, float d) {
	float z = PP.A.w > 0.5 ? d * 2.0 - 1.0 : d;
	vec4 w = F.InvViewProj * vec4(uv * 2.0 - 1.0, z, 1.0);
	return (F.View * vec4(w.xyz / w.w, 1.0)).xyz;
}

float Estimate(vec2 uv, vec3 P, vec3 n) {
	vec2 size = vec2(textureSize(tDepth, 0));
	float radius = PP.A.x;
	// Radius on screen, in pixels (orthographic: the same everywhere)
	float pixels = radius * F.Proj[1][1] * 0.5 * size.y / (F.Proj[3][3] > 0.5 ? 1.0 : max(-P.z, 1e-3));
	if (pixels < 1.0) return 1.0;
	pixels = min(pixels, 0.25 * size.y);
	// Interleaved gradient noise, moved every frame (the temporal passes average it)
	vec2 pix = gl_FragCoord.xy + float(int(PP.A.z) & 63) * vec2(5.588238, 3.0);
	float angle = 6.2831853 * fract(52.9829189 * fract(dot(pix, vec2(0.06711056, 0.00583715))));
	float sum = 0.0;
	float r2 = radius * radius, bias = 0.002 * max(-P.z, 1.0);
	for (int i = 0; i < SAMPLES; i++) {
		float a = (float(i) + 0.5) / float(SAMPLES);
		float t = a * TURNS * 6.2831853 + angle;
		vec2 q = uv + vec2(cos(t), sin(t)) * (a * pixels) / size;
		if (any(lessThan(q, vec2(0.0))) || any(greaterThan(q, vec2(1.0)))) continue;
		float d = textureLod(tDepth, q, 0.0).r;
		if (d >= 1.0) continue;
		vec3 v = ViewAt(q, d) - P;
		float vv = dot(v, v);
		float falloff = max(1.0 - vv / r2, 0.0);
		sum += falloff * max(dot(v, n) - bias, 0.0) / (vv + 0.01 * r2);
	}
	return clamp(1.0 - 2.0 * PP.A.y * sum / float(SAMPLES), 0.0, 1.0);
}

float Blur(vec2 uv, vec3 P, vec3 n) {
	vec2 texel = PP.B.xy / vec2(textureSize(tOcclusion, 0));
	float sum = 0.0, total = 0.0;
	float tolerance = 0.03 * max(-P.z, 0.1);
	for (int i = -4; i <= 4; i++) {
		vec2 q = uv + texel * float(i);
		float d = textureLod(tDepth, q, 0.0).r;
		if (d >= 1.0) continue;
		vec3 Q = ViewAt(q, d);
		vec3 m = normalize(mat3(F.View) * textureLod(tNormalRough, q, 0.0).xyz);
		float w = exp(-float(i * i) / 8.0) * exp(-abs(dot(Q - P, n)) / tolerance) * pow(max(dot(m, n), 0.0), 8.0);
		sum += textureLod(tOcclusion, q, 0.0).r * w;
		total += w;
	}
	return total > 1e-4 ? sum / total : textureLod(tOcclusion, uv, 0.0).r;
}

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	float depth = textureLod(tDepth, uv, 0.0).r;
	vec4 nr = textureLod(tNormalRough, uv, 0.0);
	oOcclusion = 1.0;
	if (depth >= 1.0 || dot(nr.xyz, nr.xyz) < 0.01) return;
	vec3 P = ViewAt(uv, depth);
	vec3 n = normalize(mat3(F.View) * nr.xyz);
	oOcclusion = PP.Flags.x == 0 ? Estimate(uv, P, n) : Blur(uv, P, n);
}
