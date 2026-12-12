// Fragment:
// Screen-space reflections into the HDR image (additive): where the march hit, its colour replaces the ambient
// reflection (light probes or HDRI) the lighting pass added. tSrc = post/ssr.frag (hit colour * blend, blend),
// 3x3 filtered; tSrc2 = reflection weight (rgb); tSrc3 = the ambient reflection added. A.xy = texel of tSrc

#include "common.glsl"

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	vec2 t = PP.A.xy * 1.5;
	vec4 s = vec4(0.0);
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++)
			s += texture(tSrc, uv + vec2(x, y) * t) * ((x == 0 && y == 0) ? 0.25 : 0.09375);
	vec3 weight = textureLod(tSrc2, uv, 0.0).rgb;
	vec3 ambient = textureLod(tSrc3, uv, 0.0).rgb;
	oColor = vec4(weight * s.rgb - ambient * min(s.a, 1.0), 1.0);
}
