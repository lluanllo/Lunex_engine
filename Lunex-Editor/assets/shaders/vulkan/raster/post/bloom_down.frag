// Fragment:
// 13-tap downsample (CoD: AW), soft threshold on the first level. A.xy = source texel, A.z threshold, Flags.x apply

#include "common.glsl"

// Flags.y: only light sources (HDR alpha = emitted part; very bright pixels count too)
vec3 S(vec2 uv) {
	vec4 c = texture(tSrc, uv);
	if (PP.Flags.y != 0) c.rgb *= max(clamp(c.a, 0.0, 1.0), smoothstep(5.0, 12.0, max(c.r, max(c.g, c.b))));
	return c.rgb;
}
void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	vec2 t = PP.A.xy;
	vec3 A = S(uv);
	vec3 B = S(uv + t * vec2(-1, -1)), C = S(uv + t * vec2(1, -1)), D = S(uv + t * vec2(-1, 1)), E = S(uv + t * vec2(1, 1));
	vec3 F1 = S(uv + t * vec2(-2, -2)), G = S(uv + t * vec2(0, -2)), H = S(uv + t * vec2(2, -2)), I = S(uv + t * vec2(-2, 0));
	vec3 J = S(uv + t * vec2(2, 0)), K = S(uv + t * vec2(-2, 2)), L2 = S(uv + t * vec2(0, 2)), M2 = S(uv + t * vec2(2, 2));
	vec3 c = A * 0.125 + (B + C + D + E) * 0.09375 + (F1 + H + K + M2) * 0.03125 + (G + I + J + L2) * 0.0625;
	if (PP.Flags.x != 0) {
		float threshold = PP.A.z;
		float brightness = max(c.r, max(c.g, c.b));
		float knee = threshold * 0.5;
		float soft = clamp(brightness - threshold + knee, 0.0, 2.0 * knee);
		soft = soft * soft / (4.0 * knee + 1e-5);
		c *= max(max(soft, brightness - threshold) / max(brightness, 1e-5), 0.0);
	}
	oColor = vec4(min(c, vec3(65000.0)), 1.0);
}
