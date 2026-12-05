// Fragment:
// Selection outline: 2 px edge around the mask

#include "../lib/common.glsl"

layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;
layout(set = 1, binding = 0) uniform sampler2D tMask;
void main() {
	ivec2 size = textureSize(tMask, 0);
	ivec2 p = ivec2(gl_FragCoord.xy);
	if (texelFetch(tMask, p, 0).r > 0.5) discard;
	float hit = 0.0;
	for (int y = -2; y <= 2; y++)
		for (int x = -2; x <= 2; x++) {
			if (x * x + y * y > 5) continue;
			ivec2 q = clamp(p + ivec2(x, y), ivec2(0), size - 1);
			hit = max(hit, texelFetch(tMask, q, 0).r);
		}
	if (hit < 0.5) discard;
	oColor = F.OutlineColor;
}
