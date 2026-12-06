// Fragment:
// Motion vectors for the upscaler (DLSS), at the render resolution: the meshes' from the
// G-buffer, the rest (sky) reprojected from the depth with the camera's motion
// (set and push: motion_vectors.glsl)

#include "motion_vectors.glsl"

layout(location = 0) out vec2 oMotion;

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	oMotion = Velocity(uv, textureLod(tDepth, uv, 0.0).r);
}
