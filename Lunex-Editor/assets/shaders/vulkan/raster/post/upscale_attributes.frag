// Fragment:
// After the upscale: the scene's depth, entity IDs and velocity (render resolution) brought to
// the view's resolution, so the passes after it (picking, grid, outline, motion blur, depth of
// field) read one size. The scene was drawn a sub-pixel off (A.xy: that offset in uv): it is
// undone here. Depth is interpolated over flat surfaces (it is affine in screen space there, so
// the grid does not fight with a stepped floor) and taken from the nearest texel at edges; the
// IDs and the velocity always from the nearest. Binding 3 holds the entity IDs (integer, only fetched)
// (set and push: motion_vectors.glsl)

#include "motion_vectors.glsl"

layout(set = 0, binding = 3) uniform isampler2D tEntity;
layout(location = 0) out int oEntity;
layout(location = 1) out vec2 oVelocity;

void main() {
	ivec2 size = textureSize(tDepth, 0);
	vec2 t = (vNDC * 0.5 + 0.5 + P.A.xy) * vec2(size) - 0.5;
	ivec2 base = ivec2(floor(t));
	vec2 f = t - vec2(base);
	ivec2 hi = size - 1;
	float d00 = texelFetch(tDepth, clamp(base, ivec2(0), hi), 0).r;
	float d10 = texelFetch(tDepth, clamp(base + ivec2(1, 0), ivec2(0), hi), 0).r;
	float d01 = texelFetch(tDepth, clamp(base + ivec2(0, 1), ivec2(0), hi), 0).r;
	float d11 = texelFetch(tDepth, clamp(base + ivec2(1, 1), ivec2(0), hi), 0).r;
	ivec2 nearest = clamp(base + ivec2(round(f)), ivec2(0), hi);

	float lo = min(min(d00, d10), min(d01, d11)), up = max(max(d00, d10), max(d01, d11));
	bool planar = up < 1.0 && abs((d00 + d11) - (d10 + d01)) <= max(1e-6, 0.01 * (up - lo));
	gl_FragDepth = planar ? mix(mix(d00, d10, f.x), mix(d01, d11, f.x), f.y) : texelFetch(tDepth, nearest, 0).r;
	oEntity = texelFetch(tEntity, nearest, 0).r;
	oVelocity = texelFetch(tVelocity, nearest, 0).rg;
}
