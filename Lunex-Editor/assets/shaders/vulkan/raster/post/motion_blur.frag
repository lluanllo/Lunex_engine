// Fragment:
// Motion blur: each pixel gathers the HDR image along the way it moved on the screen while the
// shutter was open. Meshes bring their motion in the G-buffer (velocity image); the rest (sky,
// path traced views) moves only with the camera: reprojected from the depth.
// A: texel xy, shutter (fraction of the frame), longest blur (uv)  Flags.x: samples (rest: motion_vectors.glsl)

#include "motion_vectors.glsl"

layout(location = 0) out vec4 oColor;

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	vec4 center = textureLod(tColor, uv, 0.0);
	float depth = textureLod(tDepth, uv, 0.0).r;
	vec2 v = Velocity(uv, depth) * P.A.z;
	float len = length(v);
	if (len > P.A.w) v *= P.A.w / len;
	float pixels = length(v / P.A.xy);
	if (pixels < 0.5) { oColor = center; return; }

	int n = clamp(P.Flags.x, 2, 64);
	float jitter = IGN(gl_FragCoord.xy) - 0.5;
	vec4 sum = center;
	float weight = 1.0;
	for (int i = 0; i < n; i++) {
		float t = (float(i) + 0.5 + jitter) / float(n) - 0.5;   // shutter centered on the frame
		vec2 s = uv + v * t;
		float sd = textureLod(tDepth, s, 0.0).r;
		// A still mesh in front does not smear over what moves behind it
		float w = 1.0;
		if (sd < depth) w = clamp(length(Velocity(s, sd) * P.A.z / P.A.xy) / pixels, 0.0, 1.0);
		sum += textureLod(tColor, s, 0.0) * w;
		weight += w;
	}
	oColor = sum / weight;
}
