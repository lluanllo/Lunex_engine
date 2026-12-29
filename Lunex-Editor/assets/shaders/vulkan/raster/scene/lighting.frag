// Fragment:
// Deferred lighting: every pixel the G-buffer covers is shaded once, with every light, shadow and
// the environment (lib/shading.glsl, the same code forward materials use), and the caustics (lib/caustics.glsl).
// Sky pixels are left to sky.frag, drawn next in the same pass.

#include "../lib/common.glsl"
#include "../lib/shading.glsl"
#include "../lib/gbuffer.glsl"
#include "../lib/contact_shadow.glsl"
#include "../lib/caustics.glsl"

layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;      // HDR, alpha = emitted fraction (bloom mask)
layout(location = 1) out vec4 oSpecular;   // ambient reflection weight (rgb) and glossiness (a), for the screen-space reflections
layout(location = 2) out vec4 oReflection; // ambient reflection added to oColor (the screen-space reflections replace it)

layout(set = 1, binding = 0) uniform sampler2D gEmission;
layout(set = 1, binding = 1) uniform sampler2D gNormalRough;
layout(set = 1, binding = 2) uniform sampler2D gSurface;
layout(set = 1, binding = 3) uniform sampler2D gAlbedo;
layout(set = 1, binding = 4) uniform isampler2D gLobes;
layout(set = 1, binding = 5) uniform sampler2D gDepth;
layout(set = 1, binding = 6) uniform sampler2D gOcclusion;   // screen-space ambient occlusion (scene/ambient_occlusion.frag)

vec3 WorldAt(ivec2 px, float depth) {
	vec4 w = F.InvViewProj * vec4((vec2(px) + 0.5) * F.Viewport.zw * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
	return w.xyz / w.w;
}

// Normal of the face at P, from the depth around it: on each axis, the neighbour that is in the same surface
vec3 FaceNormalAt(ivec2 px, float depth, vec3 P, vec3 N) {
	vec3 side[2];
	for (int axis = 0; axis < 2; axis++) {
		ivec2 o = axis == 0 ? ivec2(1, 0) : ivec2(0, 1);
		ivec2 a = min(px + o, ivec2(F.Viewport.xy) - 1), b = max(px - o, ivec2(0));
		float da = texelFetch(gDepth, a, 0).r, db = texelFetch(gDepth, b, 0).r;
		bool ahead = b == px || (a != px && abs(da - depth) < abs(db - depth));
		side[axis] = ahead ? WorldAt(a, da) - P : P - WorldAt(b, db);
	}
	vec3 n = cross(side[0], side[1]);
	float l = length(n);
	if (l < 1e-20) return N;
	n *= (dot(n, N) < 0.0 ? -1.0 : 1.0) / l;
	return dot(n, N) > 0.25 ? n : N;   // something thinner than a pixel: both neighbours are other surfaces
}

void main() {
	ivec2 px = ivec2(gl_FragCoord.xy);
	float depth = texelFetch(gDepth, px, 0).r;
	if (depth >= 1.0) discard;

	vec4 emission = texelFetch(gEmission, px, 0);
	vec4 nr = texelFetch(gNormalRough, px, 0);
	vec4 surface = texelFetch(gSurface, px, 0);
	vec4 albedo = texelFetch(gAlbedo, px, 0);
	GSurface s = PlainSurface(albedo.rgb, albedo.a, normalize(nr.xyz), nr.a, surface.rgb, surface.a, emission.rgb);
	s.Aniso = emission.a;
	UnpackLobes(texelFetch(gLobes, px, 0), s);

	// World position from the depth (GL clip space z)
	vec4 world = F.InvViewProj * vec4(vNDC, depth * 2.0 - 1.0, 1.0);
	vec3 P = world.xyz / world.w;
	vec3 V = ViewDir(P);

	gSubsurface = s.Subsurface;
	gCoat = s.Coat; gCoatRough = s.CoatRough; gCoatTint = s.CoatTint;
	gSheen = s.Sheen; gSheenRough = s.SheenRough; gSheenTint = s.SheenTint;
	gAniso = s.Aniso; gTangent = s.Tangent;
	gAreaOcclusion = texelFetch(gOcclusion, px, 0).r;
	gFaceN = FaceNormalAt(px, depth, P, s.N);
	gSunContact = 1.0;
	if (F.Counts.z >= 0 && F.ShadowParams.x > 0.5) {
		vec3 sun = normalize(-L[F.Counts.z].DirType.xyz);
		if (dot(s.N, sun) > 0.0) gSunContact = ContactShadow(gDepth, P + gFaceN * 0.01, gFaceN, sun);
	}
	s.AO *= gAreaOcclusion;
	vec3 color = Shade(P, s.N, V, s.Albedo, s.F0, s.Metallic, max(s.Roughness, 0.045), s.AO) + s.Emission;
	color += CausticIrradiance(P, s.N) * s.Albedo * ((1.0 - s.Metallic) / PI);
	oColor = vec4(color, LightFraction(s.Emission, color));

	float glossy = (1.0 - s.Roughness) * (1.0 - s.Roughness);
	oSpecular = vec4(clamp(gReflectionWeight, 0.0, 1.0), glossy);
	oReflection = vec4(gReflection, 0.0);
}
