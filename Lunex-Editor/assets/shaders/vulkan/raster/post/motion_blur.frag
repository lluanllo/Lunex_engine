// Fragment:
// Motion blur: each pixel gathers the HDR image along the way it moved on the screen while the
// shutter was open. Meshes bring their motion in the G-buffer (velocity image); the rest (sky,
// path traced views) moves only with the camera: reprojected from the depth.
// A: texel xy, shutter (fraction of the frame), longest blur (uv)  B.x: 1 = depth from GL clip space
// Flags: x samples, y 1 = the velocity image is valid  Reproject: this frame's clip space to the last one's

#version 450
layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;
layout(set = 0, binding = 0) uniform sampler2D tColor;
layout(set = 0, binding = 1) uniform sampler2D tVelocity;
layout(set = 0, binding = 2) uniform sampler2D tDepth;
layout(push_constant) uniform Push { vec4 A; vec4 B; vec4 C; ivec4 Flags; mat4 Reproject; } P;

float IGN(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }

// Screen uv moved since last frame, before the shutter
vec2 Velocity(vec2 uv, float depth) {
	if (P.Flags.y == 1 && depth < 1.0) return textureLod(tVelocity, uv, 0.0).rg;
	float z = P.B.x > 0.5 ? depth * 2.0 - 1.0 : depth;
	vec4 prev = P.Reproject * vec4(uv * 2.0 - 1.0, z, 1.0);
	if (prev.w <= 1e-6) return vec2(0.0);
	return uv - (prev.xy / prev.w * 0.5 + 0.5);
}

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
