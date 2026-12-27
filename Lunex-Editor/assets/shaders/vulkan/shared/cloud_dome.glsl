// The clouds in every direction around the camera (raster/volume/cloud_dome.comp), as an octahedral map: rgb their light, a how much
// of the sky behind they let through. Four slices, each as wide as a cone: a sharp one and three blurred ones.
// Shared by raster/lib/shading.glsl, the compute that fills it and the path tracer (pathtracer/lib/common.glsl)

#include "octahedral.glsl"

const float kDomeCones[4] = float[](0.014, 0.044, 0.14, 0.44);   // radians: half the angle of the cone each slice holds

vec3 DomeDirection(ivec2 t, int size) { return TileTexelDirection(t, size).xzy; }   // (the edges of the map under the ground)
vec2 DomeUV(vec3 d, float size) { return (1.0 + (OctEncode(d.xzy) * 0.5 + 0.5) * (size - 2.0)) / size; }

vec4 DomeClouds(sampler3D dome, vec3 d, float cone) {
	float slice = clamp(log(max(cone, 1e-4) / kDomeCones[0]) / log(kDomeCones[1] / kDomeCones[0]), 0.0, 3.0);
	return textureLod(dome, vec3(DomeUV(d, float(textureSize(dome, 0).x)), (slice + 0.5) / 4.0), 0.0);
}
