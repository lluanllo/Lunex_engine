// Fragment:
// 3x3 filter of a noisy lower-resolution effect (screen-space reflections, light shafts), added
// onto the HDR image. A.xy = texel of the source

#include "common.glsl"

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	vec2 t = PP.A.xy * 1.5;
	vec3 s = vec3(0.0);
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++)
			s += texture(tSrc, uv + vec2(x, y) * t).rgb * ((x == 0 && y == 0) ? 0.25 : 0.09375);
	oColor = vec4(s, 1.0);
}
