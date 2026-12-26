// Vertex: a particle that faces the camera (or lies along its motion). SHADOW: the sun, into the map of Volumes/SmokeShadowMap

#include "common.glsl"

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vCorner;    // -1..1
layout(location = 2) out vec3 vDepth;     // view depth, 1 / softness, share of the life
layout(location = 3) out flat vec3 vRandom;
layout(location = 4) out flat vec3 vLight;   // where its light comes from, seen from the sprite (right, up, to the eye)
void main() {
#ifdef SHADOW
	uint slot = SlotOf(uint(gl_InstanceIndex) * uint(PP.Info.y));
	Particle q = Part[slot];
	if (!(q.PosAge.w < q.VelLife.w)) { gl_Position = vec4(2.0, 2.0, 0.0, 1.0); return; }
	const mat3 axes = transpose(mat3(F.SmokeMap));
#else
	uint slot = Order[gl_InstanceIndex];
	Particle q = Part[slot];
#endif
	float t = clamp(q.PosAge.w / q.VelLife.w, 0.0, 1.0), size = SizeAt(q, t);
	vec3 p = WorldPosition(q);
	vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1) * 2.0 - 1.0;
#ifdef SHADOW
	vec3 toEye = -axes[2], right = normalize(axes[0]), up = normalize(axes[1]);
#else
	vec3 toEye = ViewDir(p), right = vec3(F.View[0][0], F.View[1][0], F.View[2][0]), up = vec3(F.View[0][1], F.View[1][1], F.View[2][1]);
#endif
	vec2 extent = vec2(0.5 * size);
	vec3 v = WorldVelocity(q), across = v - toEye * dot(v, toEye);
	if (EM.Size.w > 0.0 && dot(across, across) > 1e-8) {
		up = normalize(across);
		right = cross(up, toEye);
		extent.y += 0.5 * length(across) * EM.Size.w;
	}
	else {
		float c = cos(AngleOf(q)), s = sin(AngleOf(q));
		vec3 r = right * c + up * s;
		up = up * c - right * s;
		right = r;
	}
	vColor = ColorAt(t) * TintOf(q);
	vLight = vec3(0.0);
#ifndef SHADOW
	if (Has(kLit)) {
		vColor.rgb *= Lit[slot].rgb;
		vec3 from = unpackUnorm4x8(floatBitsToUint(Lit[slot].w)).xyz * 2.0 - 1.0;
		vLight = vec3(dot(from, right), dot(from, up), dot(from, toEye));
	}
	// Gone by the time it touches the lens, where it would cover the image
	float depth = ViewDepth(p);
	if (!IsOrthographic()) vColor.a *= smoothstep(0.25, 1.0, depth / max(size, 0.05));
#else
	float depth = (F.SmokeMap * vec4(p, 1.0)).z;
#endif
	vCorner = corner;
	vDepth = vec3(depth, EM.Look.z > 0.0 ? 1.0 / EM.Look.z : 0.0, t);
	float random = RandomOf(q);
	vRandom = vec3(random, fract(random * 57.31), fract(random * 913.7));
	vec4 at = vec4(p + right * corner.x * extent.x + up * corner.y * extent.y, 1.0);
#ifdef SHADOW
	gl_Position = vec4((F.SmokeMap * at).xy, 0.0, 1.0);
#else
	vec4 clip = F.ViewProj * at;
	gl_Position = clip + vec4(F.Jitter.xy * clip.w, 0.0, 0.0);
#endif
}
