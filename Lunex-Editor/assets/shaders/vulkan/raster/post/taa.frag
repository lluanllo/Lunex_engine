// Fragment:
// Temporal anti-aliasing: the meshes are drawn a sub-pixel off each frame (FrameData.Jitter);
// this frame's image is blended into last frame's result, found along the motion vectors. The
// history is clamped to the colors around the pixel, so what was uncovered or changed does not ghost.
// A: texel xy, weight of this frame  Flags.z: 1 = the history is valid (rest: motion_vectors.glsl)
// Writes the result twice: the HDR image of this frame and the history of the next one

#include "motion_vectors.glsl"

layout(set = 0, binding = 3) uniform sampler2D tHistory;
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oHistory;

vec3 ToYCoCg(vec3 c) { return vec3(0.25 * c.r + 0.5 * c.g + 0.25 * c.b, 0.5 * c.r - 0.5 * c.b, -0.25 * c.r + 0.5 * c.g - 0.25 * c.b); }
vec3 FromYCoCg(vec3 c) { return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }
// Bright pixels count less in the blend: no flicker of tiny highlights
float Weight(vec3 c) { return 1.0 / (1.0 + dot(c, vec3(0.2126, 0.7152, 0.0722))); }

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	ivec2 px = ivec2(gl_FragCoord.xy);
	ivec2 size = textureSize(tColor, 0);
	vec4 current = texelFetch(tColor, px, 0);

	// Neighbourhood of this frame (YCoCg box) and the closest depth around (motion of edges)
	vec3 m1 = vec3(0.0), m2 = vec3(0.0);
	float closest = 1.0;
	ivec2 closestPx = px;
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++) {
			ivec2 q = clamp(px + ivec2(x, y), ivec2(0), size - 1);
			vec3 c = ToYCoCg(texelFetch(tColor, q, 0).rgb);
			m1 += c;
			m2 += c * c;
			float d = texelFetch(tDepth, q, 0).r;
			if (d < closest) { closest = d; closestPx = q; }
		}
	vec3 mean = m1 / 9.0;
	vec3 sigma = sqrt(max(m2 / 9.0 - mean * mean, vec3(0.0)));
	vec3 lo = mean - sigma * 1.25, hi = mean + sigma * 1.25;

	vec2 prevUV = uv - Velocity((vec2(closestPx) + 0.5) / vec2(size), closest);
	bool inside = all(greaterThanEqual(prevUV, vec2(0.0))) && all(lessThanEqual(prevUV, vec2(1.0)));
	vec4 result = current;
	if (P.Flags.z == 1 && inside) {
		vec3 history = FromYCoCg(clamp(ToYCoCg(textureLod(tHistory, prevUV, 0.0).rgb), lo, hi));
		float wc = P.A.z * Weight(current.rgb), wh = (1.0 - P.A.z) * Weight(history);
		result.rgb = (current.rgb * wc + history * wh) / max(wc + wh, 1e-5);
	}
	result.rgb = max(result.rgb, vec3(0.0));
	if (any(isnan(result.rgb))) result.rgb = vec3(0.0);
	oColor = result;
	oHistory = result;
}
