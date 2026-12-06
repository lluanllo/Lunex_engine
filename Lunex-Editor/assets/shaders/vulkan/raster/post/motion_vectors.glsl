// Motion of each pixel since last frame, shared by the passes that look back in time (motion
// blur, temporal anti-aliasing). Their set: color, velocity, depth (+ one more image, binding 3).
// Push: A, B (B.x: 1 = depth from GL clip space), C, Flags (Flags.y: 1 = the velocity image is
// valid), Reproject = this frame's clip space to last frame's

#version 450
layout(location = 0) in vec2 vNDC;
layout(set = 0, binding = 0) uniform sampler2D tColor;
layout(set = 0, binding = 1) uniform sampler2D tVelocity;
layout(set = 0, binding = 2) uniform sampler2D tDepth;
layout(push_constant) uniform Push { vec4 A; vec4 B; vec4 C; ivec4 Flags; mat4 Reproject; } P;

float IGN(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }

// Screen uv moved since last frame. Meshes bring theirs in the G-buffer; the rest (sky, path
// traced views) moved only with the camera: reprojected from the depth
vec2 Velocity(vec2 uv, float depth) {
	if (P.Flags.y == 1 && depth < 1.0) return textureLod(tVelocity, uv, 0.0).rg;
	float z = P.B.x > 0.5 ? depth * 2.0 - 1.0 : depth;
	vec4 prev = P.Reproject * vec4(uv * 2.0 - 1.0, z, 1.0);
	if (prev.w <= 1e-6) return vec2(0.0);
	return uv - (prev.xy / prev.w * 0.5 + 0.5);
}
