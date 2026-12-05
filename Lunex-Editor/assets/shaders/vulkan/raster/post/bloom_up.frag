// Fragment:
// 3x3 tent upsample, added onto the next bigger level. A.xy = source texel, A.z radius

#include "common.glsl"

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	vec2 t = PP.A.xy * PP.A.z;
	vec3 c = texture(tSrc, uv).rgb * 4.0;
	c += (texture(tSrc, uv + vec2(-t.x, 0)).rgb + texture(tSrc, uv + vec2(t.x, 0)).rgb + texture(tSrc, uv + vec2(0, -t.y)).rgb + texture(tSrc, uv + vec2(0, t.y)).rgb) * 2.0;
	c += texture(tSrc, uv - t).rgb + texture(tSrc, uv + t).rgb + texture(tSrc, uv + vec2(-t.x, t.y)).rgb + texture(tSrc, uv + vec2(t.x, -t.y)).rgb;
	oColor = vec4(c / 16.0, 1.0);
}
