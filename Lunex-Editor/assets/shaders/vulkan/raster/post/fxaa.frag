// Fragment:
// FXAA: smooths the edges of the tone mapped image along their direction (luma contrast),
// before the editor overlays are drawn over it. A.xy: texel

#include "common.glsl"

layout(location = 1) out int oEntity;   // not written (the pipeline masks it)

float Luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	vec2 t = PP.A.xy;
	vec3 rgbM = textureLod(tSrc, uv, 0.0).rgb;
	float lM = Luma(rgbM);
	float lNW = Luma(textureLod(tSrc, uv + vec2(-1.0, -1.0) * t, 0.0).rgb);
	float lNE = Luma(textureLod(tSrc, uv + vec2(1.0, -1.0) * t, 0.0).rgb);
	float lSW = Luma(textureLod(tSrc, uv + vec2(-1.0, 1.0) * t, 0.0).rgb);
	float lSE = Luma(textureLod(tSrc, uv + vec2(1.0, 1.0) * t, 0.0).rgb);
	float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
	float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
	if (lMax - lMin < max(0.0312, lMax * 0.125)) { oColor = vec4(rgbM, 1.0); return; }   // no edge

	// Direction along the edge, then two and four taps along it
	vec2 dir = vec2(-((lNW + lNE) - (lSW + lSE)), (lNW + lSW) - (lNE + lSE));
	float reduce = max((lNW + lNE + lSW + lSE) * 0.25 * 0.125, 1.0 / 128.0);
	float scale = 1.0 / (min(abs(dir.x), abs(dir.y)) + reduce);
	dir = clamp(dir * scale, vec2(-8.0), vec2(8.0)) * t;
	vec3 a = 0.5 * (textureLod(tSrc, uv + dir * (1.0 / 3.0 - 0.5), 0.0).rgb + textureLod(tSrc, uv + dir * (2.0 / 3.0 - 0.5), 0.0).rgb);
	vec3 b = a * 0.5 + 0.25 * (textureLod(tSrc, uv - dir * 0.5, 0.0).rgb + textureLod(tSrc, uv + dir * 0.5, 0.0).rgb);
	float lB = Luma(b);
	oColor = vec4((lB < lMin || lB > lMax) ? a : b, 1.0);
}
