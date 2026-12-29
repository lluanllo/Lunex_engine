// Traced reflections (Lighting/TracedReflections): images, buffers and constants of their steps. They work at half the size of
// the view (or all of it): `at` is a texel of theirs, FullPixel(at) the pixel of the G-buffer it stands for in this frame (each of
// those under it in turn: the mean of the frames is that of them all).
// Needs frame.glsl (compiled with TRACED)

#include "../../shared/reflection_rays.glsl"

layout(set = 1, binding = 0) uniform sampler2D tNormalRough;
layout(set = 1, binding = 1) uniform sampler2D tSpecular;     // how much of the reflection the surface sends (lighting.frag)
layout(set = 1, binding = 2) uniform sampler2D tDepth;
layout(set = 1, binding = 3) uniform sampler2D tVelocity;
layout(set = 1, binding = 4) uniform sampler2D tAmbient;      // the reflection of the probes and the sky that is in the image already
layout(set = 1, binding = 5) uniform sampler2D tScreen;       // screen-space reflections: color * share, share
layout(set = 1, binding = 6) uniform sampler2D tColor;        // color * share, share
layout(set = 1, binding = 7) uniform sampler2D tInfo;         // distance of what is reflected, frames, distance of the surface, roughness
layout(set = 1, binding = 8) uniform sampler2D tOldColor;
layout(set = 1, binding = 9) uniform sampler2D tOldInfo;
layout(set = 1, binding = 10, rgba16f) uniform image2D uColor;
layout(set = 1, binding = 11, rgba16f) uniform image2D uInfo;
layout(set = 1, binding = 12, scalar) buffer ReflectRayB { ReflectRay RR[]; };
layout(set = 1, binding = 13, scalar) buffer ReflectHitB { ReflectHit RH[]; };
layout(push_constant) uniform ReflectParams {
	ivec4 Size;    // xy of the reflections, z pixels of the view per texel (1, 2), w frame
	vec4 Look;     // x roughest surface, y strength, z 1 = depth holds GL z, w 1 = there are screen-space reflections
	ivec4 Info;    // x 1 = the last frame can be used, 2 = rays without noise (rays.comp, MIRROR), y step of the filter, zw the pixel of each block
} C;

ivec2 FullPixel(ivec2 at) { return min(at * C.Size.z + C.Info.zw, textureSize(tDepth, 0) - 1); }

vec3 WorldAt(vec2 uv, float depth) {
	vec4 w = F.InvViewProj * vec4(uv * 2.0 - 1.0, C.Look.z > 0.5 ? depth * 2.0 - 1.0 : depth, 1.0);
	return w.xyz / w.w;
}
vec3 WorldOf(ivec2 px, float depth) { return WorldAt((vec2(px) + 0.5) / vec2(textureSize(tDepth, 0)), depth); }
float ViewDistance(vec3 p) { return -(F.View * vec4(p, 1.0)).z; }

// How much of a surface's reflection is traced: nothing from the roughest on
float TracedShare(float rough) { return (1.0 - smoothstep(C.Look.x * 0.75, C.Look.x, rough)) * C.Look.y; }

vec3 Unoct(uint p) {
	vec2 e = unpackSnorm2x16(p);
	vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
	float t = max(-n.z, 0.0);
	n.xy += vec2(n.x >= 0.0 ? -t : t, n.y >= 0.0 ? -t : t);
	return normalize(n);
}
uint Oct(vec3 n) {
	n /= abs(n.x) + abs(n.y) + abs(n.z);
	vec2 s = vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
	return packSnorm2x16(n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * s);
}
