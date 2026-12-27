// Fragment:
// Screen-space reflections: view-space march against the depth buffer (same algorithm as the GL pass).
// Out: the hit colour times its blend (rgb) and the blend (a): post/ssr_resolve.frag puts it in place of the
// ambient reflection the lighting pass added

#include "../lib/frame.glsl"
layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;
layout(set = 1, binding = 0) uniform sampler2D tNormalRough;
layout(set = 1, binding = 1) uniform sampler2D tSpecular;
layout(set = 1, binding = 2) uniform sampler2D tDepth;
layout(set = 1, binding = 3) uniform sampler2D tColor;
// A: max distance, thickness, max roughness, intensity. B: x edge fade, y 1 = depth holds GL z (clip control),
// z 1 = traced reflections follow: only what is sharp and sure is taken. Flags.x steps
layout(push_constant) uniform SSRParams { vec4 A; vec4 B; vec4 C; ivec4 Flags; } PP;
float IGN(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
vec3 ViewPosAt(vec2 uv, float d) {
	float z = PP.B.y > 0.5 ? d * 2.0 - 1.0 : d;
	vec4 w = F.InvViewProj * vec4(uv * 2.0 - 1.0, z, 1.0);
	return (F.View * vec4(w.xyz / w.w, 1.0)).xyz;
}
vec3 ViewPosAt(vec2 uv) { return ViewPosAt(uv, textureLod(tDepth, uv, 0.0).r); }
vec2 ProjectToUV(vec3 v) { vec4 c = F.Proj * vec4(v, 1.0); return c.xy / c.w * 0.5 + 0.5; }
void main() {
	vec2 uv0 = vNDC * 0.5 + 0.5;
	float depth = textureLod(tDepth, uv0, 0.0).r;
	vec4 nr = textureLod(tNormalRough, uv0, 0.0);
	vec4 specular = textureLod(tSpecular, uv0, 0.0);   // rgb: ambient reflection weight, a: glossiness
	vec3 weight = specular.rgb;
	float roughness = nr.a;
	if (depth >= 1.0 || dot(nr.xyz, nr.xyz) < 0.01 || roughness > PP.A.z || max(weight.r, max(weight.g, weight.b)) < 0.002) { oColor = vec4(0.0); return; }
	vec3 viewPos = ViewPosAt(uv0, depth);
	vec3 viewN = normalize(mat3(F.View) * nr.xyz);
	vec3 V = F.Proj[3][3] > 0.5 ? vec3(0.0, 0.0, 1.0) : normalize(-viewPos);
	vec3 R = normalize(reflect(-V, viewN));
	// Rays pointing back at the camera rarely hit anything visible on screen
	float facingFade = 1.0 - smoothstep(0.25, 0.6, R.z);
	if (facingFade <= 0.0) { oColor = vec4(0.0); return; }
	int steps = max(PP.Flags.x, 1);
	float stepLen = PP.A.x / float(steps);
	float jitter = IGN(gl_FragCoord.xy);
	vec3 origin = viewPos + viewN * 0.02;
	vec3 prevP = origin, hitP = vec3(0.0);
	bool hit = false;
	float traveled = 0.0;
	for (int i = 1; i <= steps; i++) {
		traveled = (float(i) - 1.0 + jitter) * stepLen;
		vec3 p = origin + R * traveled;
		vec2 uv = ProjectToUV(p);
		if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) break;
		if (p.z > -0.01) break;
		float d = textureLod(tDepth, uv, 0.0).r;
		if (d >= 1.0) { prevP = p; continue; }
		float delta = ViewPosAt(uv, d).z - p.z;
		if (delta > 0.0 && delta < PP.A.y + stepLen) { hit = true; hitP = p; break; }
		prevP = p;
	}
	if (!hit) { oColor = vec4(0.0); return; }
	vec3 a = prevP, b = hitP;
	for (int i = 0; i < 6; i++) { vec3 m = (a + b) * 0.5; if (ViewPosAt(ProjectToUV(m)).z - m.z > 0.0) b = m; else a = m; }
	vec2 hitUV = ProjectToUV(b);
	// The coarse test accepts thickness + step: verify (rays passing behind objects stretch otherwise)
	float hitDelta = ViewPosAt(hitUV).z - b.z;
	if (hitDelta > PP.A.y) { oColor = vec4(0.0); return; }
	float hitFade = 1.0 - smoothstep(PP.A.y * 0.35, PP.A.y, hitDelta);
	vec3 hitN = normalize(mat3(F.View) * textureLod(tNormalRough, hitUV, 0.0).xyz);
	if (dot(hitN, R) > 0.0) { oColor = vec4(0.0); return; }
	vec2 edge = smoothstep(vec2(0.0), vec2(PP.B.x), hitUV) * smoothstep(vec2(0.0), vec2(PP.B.x), 1.0 - hitUV);
	float confidence = edge.x * edge.y * (1.0 - smoothstep(0.6, 1.0, traveled / PP.A.x)) *
		(1.0 - smoothstep(PP.A.z * 0.5, PP.A.z, roughness)) * facingFade * hitFade;
	float gloss = PP.B.z > 0.5 ? 1.0 - smoothstep(0.08, 0.25, roughness) : specular.a;
	float blend = clamp(confidence * gloss * PP.A.w, 0.0, 1.0);
	oColor = vec4(textureLod(tColor, hitUV, 0.0).rgb * blend, blend);
}
