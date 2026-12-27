// Fragment:
// HDR -> 8 bit. A: bloom intensity, exposure, gamma, CA intensity. B: vignette intensity, roundness, smoothness.
// Flags: bloom, vignette, chromatic aberration, tone map operator
// White, Shadows, Mids, Highlights: the colour grading. Compiled with: TONEMAP_ONLY (no entity output)

#include "common.glsl"
#include "../../../shared/color_grade.glsl"

#ifndef TONEMAP_ONLY   // the FXAA path tone maps into an image of its own
layout(location = 1) out int oEntity;
#endif
vec3 ACESFilm(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
vec3 U2(vec3 x) { const float A = 0.15, B = 0.50, C = 0.10, D = 0.20, E = 0.02, F = 0.30; return ((x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F)) - E / F; }
vec3 SampleCA(vec2 uv, float intensity) {
	vec2 center = uv - 0.5;
	vec2 offset = center * (dot(center, center) * intensity * 0.04);
	vec2 uvR = uv + offset, uvB = uv - offset;
	vec2 fR = smoothstep(vec2(0.0), vec2(0.02), uvR) * smoothstep(vec2(0.0), vec2(0.02), 1.0 - uvR);
	vec2 fB = smoothstep(vec2(0.0), vec2(0.02), uvB) * smoothstep(vec2(0.0), vec2(0.02), 1.0 - uvB);
	vec3 c = texture(tSrc, uv).rgb;
	return vec3(mix(c.r, texture(tSrc, clamp(uvR, 0.001, 0.999)).r, fR.x * fR.y), c.g, mix(c.b, texture(tSrc, clamp(uvB, 0.001, 0.999)).b, fB.x * fB.y));
}
void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	vec3 color = PP.Flags.z != 0 ? SampleCA(uv, PP.A.w) : texture(tSrc, uv).rgb;
	if ((PP.Flags.x & 1) != 0) color += texture(tSrc2, uv).rgb * PP.A.x;
	if ((PP.Flags.x & 2) != 0) color += texture(tSrc3, uv).rgb * PP.B.w;   // lens flare
	color = GradeColor(color * PP.A.y, PP.White, PP.Shadows, PP.Mids, PP.Highlights);
	if (PP.Flags.w == 0) color = ACESFilm(color);
	else if (PP.Flags.w == 1) color = color / (color + 1.0);
	else if (PP.Flags.w == 2) color = U2(color * 2.0) / U2(vec3(11.2));
	color = pow(max(color, vec3(0.0)), vec3(1.0 / max(PP.A.z, 0.01)));
	if (PP.Flags.y != 0) {
		vec2 c = uv - 0.5;
		c.x *= PP.B.y;
		color *= 1.0 - smoothstep(1.0 - PP.B.z, 1.0, length(c) * 2.0 * PP.B.x);
	}
	oColor = vec4(color, 1.0);
#ifndef TONEMAP_ONLY
	oEntity = 0;
#endif
}
