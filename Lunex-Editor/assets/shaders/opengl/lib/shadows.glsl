// Shadow maps of the OpenGL renderer: one atlas (cascades of the sun, spot tiles, point light faces) and the
// colored shadows of transmissive casters. Needs: pbr.glsl
#include "pbr.glsl"

// ============ SHADOW SYSTEM (UBO binding=7) ============
#define MAX_SHADOW_CASCADES 6
#define MAX_SHADOW_LIGHTS 16

#define SHADOW_TYPE_NONE 0
#define SHADOW_TYPE_DIRECTIONAL 1
#define SHADOW_TYPE_SPOT 2
#define SHADOW_TYPE_POINT 3

struct ShadowCascadeData {
	mat4 ViewProjection;
	float SplitDepth;
	float TexelWorldSize;
	float DepthRange;     // world depth of the box (shadow map 0..1)
	float _pad3;
};

struct ShadowLightData {
	mat4 ViewProjection[6];
	vec4 ShadowParams;
	vec4 ShadowParams2;
	vec4 FaceRect[6];     // point lights: the tile of each face (uv offset xy, uv scale z, atlas layer w)
};

layout(std140, binding = 7) uniform ShadowData {
	int u_NumShadowLights;
	int u_CSMCascadeCount;
	float u_MaxShadowDistance;
	float u_DistanceSofteningStart;

	float u_DistanceSofteningMax;
	float u_SkyTintStrength;
	int u_ShadowFilterMode;
	float u_ShadowSoftness;
	ShadowCascadeData u_Cascades[MAX_SHADOW_CASCADES];
	// Read in place (u_Shadows[i].Field): a local copy of an entry indexed by face or cascade at run time goes
	// to local memory, per light and pixel (it cost most of the lighting pass)
	ShadowLightData u_Shadows[MAX_SHADOW_LIGHTS];
};

// ============ SHADOW ATLAS SAMPLER ============
layout (binding = 11) uniform sampler2DArrayShadow u_ShadowAtlas;
layout (binding = 19) uniform sampler2DArray u_ShadowAtlasDepth;   // the same atlas, its depths (physical filter)

// ============ SHADOW SAMPLING ============

const vec2 poissonDisk[16] = vec2[](
	vec2(-0.94201624, -0.39906216), vec2( 0.94558609, -0.76890725),
	vec2(-0.09418410, -0.92938870), vec2( 0.34495938,  0.29387760),
	vec2(-0.91588581,  0.45771432), vec2(-0.81544232, -0.87912464),
	vec2(-0.38277543,  0.27676845), vec2( 0.97484398,  0.75648379),
	vec2( 0.44323325, -0.97511554), vec2( 0.53742981, -0.47373420),
	vec2(-0.26496911, -0.41893023), vec2( 0.79197514,  0.19090188),
	vec2(-0.24188840,  0.99706507), vec2(-0.81409955,  0.91437590),
	vec2( 0.19984126,  0.78641367), vec2( 0.14383161, -0.14100790)
);

float ShadowNoise(vec2 p) {
	return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

// Hard: one hardware-filtered tap (2x2 bilinear compare).
// Soft: 16-tap Poisson disk rotated per pixel - the random rotation turns the
// stepped "layers" of a fixed kernel into fine noise that reads as a smooth penumbra.
// The taps stay inside `bounds` (min xy, max xy): a tile does not read its neighbours
float SampleShadowPCFIn(float layer, vec2 uv, float compareDepth, float radius, float resolution, vec4 bounds) {
	if (u_ShadowFilterMode == 0 || radius <= 0.0) {
		return texture(u_ShadowAtlas, vec4(clamp(uv, bounds.xy, bounds.zw), layer, compareDepth));
	}
	float texelSize = 1.0 / resolution;
	float angle = ShadowNoise(gl_FragCoord.xy) * 6.2831853;
	float s = sin(angle), c = cos(angle);
	mat2 rot = mat2(c, s, -s, c);
	float shadow = 0.0;
	for (int i = 0; i < 16; i++) {
		vec2 offset = rot * poissonDisk[i] * radius * texelSize;
		shadow += texture(u_ShadowAtlas, vec4(clamp(uv + offset, bounds.xy, bounds.zw), layer, compareDepth));
	}
	return shadow / 16.0;
}

float SampleShadowPCF(float layer, vec2 uv, float compareDepth, float radius, float resolution) {
	return SampleShadowPCFIn(layer, uv, compareDepth, radius, resolution, vec4(0.0, 0.0, 1.0, 1.0));
}

// Find the shadow entry owned by the light at 'lightIndex' (ShadowParams2.z = light index)
// ---- Tinted shadows: light through glass / transmissive casters (OpenGL renderer) ----
layout (binding = 17) uniform sampler2DArray u_ShadowTintDepth;
layout (binding = 18) uniform sampler2DArray u_ShadowTintColor;

vec3 SampleShadowTint(float layer, vec3 projCoords) {
	if (projCoords.x < 0.0 || projCoords.x > 1.0 || projCoords.y < 0.0 || projCoords.y > 1.0 || projCoords.z > 1.0) return vec3(1.0);
	vec2 texel = 1.0 / vec2(textureSize(u_ShadowTintDepth, 0).xy);
	vec3 sum = vec3(0.0);
	for (int i = 0; i < 4; i++) {
		vec2 o = (vec2(float(i & 1), float(i >> 1)) - 0.5) * texel * 1.5;
		vec3 uvl = vec3(projCoords.xy + o, layer);
		float d = texture(u_ShadowTintDepth, uvl).r;
		sum += (projCoords.z > d + 0.0015) ? texture(u_ShadowTintColor, uvl).rgb : vec3(1.0);
	}
	return sum * 0.25;
}

vec3 DirectionalShadowTint(int shadowIndex, vec3 fragPos, vec3 normal, float viewDepth) {
	if (shadowIndex < 0 || shadowIndex >= u_NumShadowLights || viewDepth > u_MaxShadowDistance) return vec3(1.0);
	int count = clamp(u_CSMCascadeCount, 1, MAX_SHADOW_CASCADES);
	int cascade = count - 1;
	for (int c = 0; c < count; c++) { if (viewDepth < u_Cascades[c].SplitDepth) { cascade = c; break; } }
	float texelWorld = max(u_Cascades[cascade].TexelWorldSize, 1e-4);
	vec4 lp = u_Shadows[shadowIndex].ViewProjection[cascade] * vec4(fragPos + normal * texelWorld * 3.0, 1.0);
	return SampleShadowTint(u_Shadows[shadowIndex].ShadowParams.z + float(cascade), lp.xyz / lp.w * 0.5 + 0.5);
}

vec3 SpotShadowTint(int shadowIndex, vec3 fragPos, vec3 normal) {
	if (shadowIndex < 0 || shadowIndex >= u_NumShadowLights) return vec3(1.0);
	vec4 lp = u_Shadows[shadowIndex].ViewProjection[0] * vec4(fragPos + normal * u_Shadows[shadowIndex].ShadowParams.y, 1.0);
	return SampleShadowTint(u_Shadows[shadowIndex].ShadowParams.z, lp.xyz / lp.w * 0.5 + 0.5);
}

int FindShadowForLight(int lightIndex) {
	for (int s = 0; s < u_NumShadowLights && s < MAX_SHADOW_LIGHTS; s++) {
		if (int(u_Shadows[s].ShadowParams2.z + 0.5) == lightIndex) return s;
	}
	return -1;
}

// One cascade lookup. Bias and filter size are expressed in world units through the
// cascade's texel size, so the shadow looks the same on both sides of a cascade split.
// Point i of n spread evenly over the unit disc, turned by phi
vec2 ShadowVogelDisk(int i, int n, float phi) {
	float r = sqrt((float(i) + 0.5) / float(n));
	float th = float(i) * 2.39996323 + phi;
	return r * vec2(cos(th), sin(th));
}

// Physical filter (PCSS): what blocks the light on average, then a filter as wide as the sun's disc
// (u_ShadowSoftness = tan of its angular radius) seen over the gap to the blocker. Sharp at contact,
// softer the farther the blocker
float SampleCascadePhysical(int s, int cascade, vec2 uv, float receiver01, vec3 normal) {
	const int kBlockerTaps = 12, kFilterTaps = 16;
	const float kMaxPenumbraTexels = 24.0, kMaxBlockerDistance = 12.0;
	float layer = u_Shadows[s].ShadowParams.z + float(cascade);
	float texel = 1.0 / u_Shadows[s].ShadowParams2.w;
	float texelWorld = max(u_Cascades[cascade].TexelWorldSize, 1e-4);
	float depthWorld = max(u_Cascades[cascade].DepthRange, 1e-3);
	mat4 vp = u_Shadows[s].ViewProjection[cascade];
	vec3 toLight = -normalize(vec3(vp[0][2], vp[1][2], vp[2][2]));   // depth grows away from the light
	float NdotL = clamp(dot(normal, toLight), 0.0, 1.0);
	float slope = min(sqrt(max(1.0 - NdotL * NdotL, 0.0)) / max(NdotL, 0.05), 3.0);
	float phi = ShadowNoise(gl_FragCoord.xy) * 6.2831853;
	float receiver = receiver01 * depthWorld;
	float searchTexels = clamp(u_ShadowSoftness * kMaxBlockerDistance / texelWorld, 2.0, kMaxPenumbraTexels);
	float blockers = 0.0, blockerSum = 0.0;
	for (int i = 0; i < kBlockerTaps; i++) {
		vec2 o = ShadowVogelDisk(i, kBlockerTaps, phi) * searchTexels;
		float d = textureLod(u_ShadowAtlasDepth, vec3(clamp(uv + o * texel, 0.0, 1.0), layer), 0.0).r * depthWorld;
		if (d < receiver - texelWorld * (1.0 + length(o) * slope)) { blockers += 1.0; blockerSum += d; }
	}
	if (blockers == 0.0) return 1.0;
	float radiusTexels = clamp((receiver - blockerSum / blockers) * u_ShadowSoftness / texelWorld, 1.0, kMaxPenumbraTexels);
	float lit = 0.0;
	for (int i = 0; i < kFilterTaps; i++) {
		vec2 o = ShadowVogelDisk(i, kFilterTaps, phi) * radiusTexels;
		float bias = texelWorld * length(o) * slope / depthWorld;
		lit += texture(u_ShadowAtlas, vec4(clamp(uv + o * texel, 0.0, 1.0), layer, receiver01 - bias));
	}
	return lit / float(kFilterTaps);
}

float SampleCascade(int s, int cascade, vec3 fragPos, vec3 normal) {
	float texelWorld = max(u_Cascades[cascade].TexelWorldSize, 1e-4);
	vec3 biasedPos = fragPos + normal * max(u_Shadows[s].ShadowParams.y, texelWorld * 1.5);
	vec4 lightSpacePos = u_Shadows[s].ViewProjection[cascade] * vec4(biasedPos, 1.0);
	vec3 projCoords = lightSpacePos.xyz / lightSpacePos.w * 0.5 + 0.5;
	if (projCoords.x < 0.0 || projCoords.x > 1.0 || projCoords.y < 0.0 || projCoords.y > 1.0 || projCoords.z > 1.0)
		return 1.0;

	float compareDepth = clamp(projCoords.z - u_Shadows[s].ShadowParams.x * 0.25, 0.0, 1.0);
	if (u_ShadowFilterMode == 2) return SampleCascadePhysical(s, cascade, projCoords.xy, compareDepth, normal);
	float radiusTexels = clamp(u_ShadowSoftness / texelWorld, 1.0, 12.0);
	return SampleShadowPCF(u_Shadows[s].ShadowParams.z + float(cascade), projCoords.xy, compareDepth, radiusTexels, u_Shadows[s].ShadowParams2.w);
}

float CalculateDirectionalShadowAtDepth(int shadowIndex, vec3 fragPos, vec3 normal, float viewDepth) {
	if (shadowIndex < 0 || shadowIndex >= u_NumShadowLights) return 1.0;
	if (viewDepth > u_MaxShadowDistance) return 1.0;

	int count = clamp(u_CSMCascadeCount, 1, MAX_SHADOW_CASCADES);

	int cascade = count - 1;
	for (int c = 0; c < count; c++) {
		if (viewDepth < u_Cascades[c].SplitDepth) { cascade = c; break; }
	}

	float shadow = SampleCascade(shadowIndex, cascade, fragPos, normal);

	// Blend into the next cascade over the last 15% of this one (no visible seam)
	if (cascade < count - 1) {
		float start = (cascade == 0) ? 0.0 : u_Cascades[cascade - 1].SplitDepth;
		float end = u_Cascades[cascade].SplitDepth;
		float blendStart = mix(start, end, 0.85);
		float t = clamp((viewDepth - blendStart) / max(end - blendStart, 1e-4), 0.0, 1.0);
		if (t > 0.0) shadow = mix(shadow, SampleCascade(shadowIndex, cascade + 1, fragPos, normal), t);
	}

	// Fade out towards the max shadow distance instead of cutting off
	// Inside the last cascade (orthographic views shadow a slab far from the eye: not 85% of the max)
	float lastStart = count > 1 ? u_Cascades[count - 2].SplitDepth : 0.0;
	float fadeStart = mix(lastStart, u_MaxShadowDistance, 0.7);
	shadow = mix(shadow, 1.0, clamp((viewDepth - fadeStart) / max(u_MaxShadowDistance - fadeStart, 1e-4), 0.0, 1.0));
	return shadow;
}


float CalculateSpotShadow(int shadowIndex, vec3 fragPos, vec3 normal) {
	if (shadowIndex < 0 || shadowIndex >= u_NumShadowLights) return 1.0;
	
	float layer = u_Shadows[shadowIndex].ShadowParams.z;
	float bias = u_Shadows[shadowIndex].ShadowParams.x;
	float normalBias = u_Shadows[shadowIndex].ShadowParams.y;
	float pcfRadius = u_Shadows[shadowIndex].ShadowParams2.y;
	float resolution = u_Shadows[shadowIndex].ShadowParams2.w;
	
	vec3 biasedPos = fragPos + normal * normalBias;
	vec4 lightSpacePos = u_Shadows[shadowIndex].ViewProjection[0] * vec4(biasedPos, 1.0);
	vec3 projCoords = lightSpacePos.xyz / lightSpacePos.w;
	projCoords = projCoords * 0.5 + 0.5;
	
	if (projCoords.x < 0.0 || projCoords.x > 1.0 ||
		projCoords.y < 0.0 || projCoords.y > 1.0 ||
		projCoords.z > 1.0) {
		return 1.0;
	}
	
	float compareDepth = projCoords.z - bias;
	return SampleShadowPCF(layer, projCoords.xy, compareDepth, pcfRadius, resolution);
}

float CalculatePointShadow(int shadowIndex, vec3 fragPos, vec3 normal, vec3 lightPos) {
	if (shadowIndex < 0 || shadowIndex >= u_NumShadowLights) return 1.0;
	
	float bias = u_Shadows[shadowIndex].ShadowParams.x;
	float normalBias = u_Shadows[shadowIndex].ShadowParams.y;
	float lightRange = u_Shadows[shadowIndex].ShadowParams2.x;
	float resolution = u_Shadows[shadowIndex].ShadowParams2.w;
	
	vec3 fragToLight = fragPos - lightPos;
	float currentDist = length(fragToLight);
	if (currentDist > lightRange) return 1.0;
	
	float normalBiasScale = max(normalBias, normalBias * (currentDist / lightRange));
	vec3 biasedFrag = fragPos + normal * normalBiasScale;
	float biasedDist = length(biasedFrag - lightPos);
	
	// Cubemap face of the point that is looked up (with the bias: choosing it from fragPos left lit seams)
	vec3 faceDir = biasedFrag - lightPos;
	vec3 absDir = abs(faceDir);
	int face;
	if (absDir.x >= absDir.y && absDir.x >= absDir.z) {
		face = faceDir.x > 0.0 ? 0 : 1;
	} else if (absDir.y >= absDir.x && absDir.y >= absDir.z) {
		face = faceDir.y > 0.0 ? 2 : 3;
	} else {
		face = faceDir.z > 0.0 ? 4 : 5;
	}
	
	// Project onto the selected face
	vec4 lightSpacePos = u_Shadows[shadowIndex].ViewProjection[face] * vec4(biasedFrag, 1.0);
	vec3 projCoords = lightSpacePos.xyz / lightSpacePos.w;
	projCoords = projCoords * 0.5 + 0.5;
	
	// Faces are rendered a little wider than 90 degrees: the filter stays inside
	
	// Compare using linear depth (matches gl_FragDepth = dist/range in depth shader)
	float normalizedDist = biasedDist / lightRange;
	float adaptiveBias = bias * mix(0.2, 1.5, currentDist / lightRange);
	float compareDepth = clamp(normalizedDist - adaptiveBias, 0.0, 1.0);
	
	// The face's tile of the atlas (half a texel in from its edges: the bilinear compare reads 2x2)
	vec4 rect = u_Shadows[shadowIndex].FaceRect[face];
	vec2 uv = rect.xy + projCoords.xy * rect.z;
	float inset = 0.5 / resolution;
	vec4 bounds = vec4(rect.xy + inset, rect.xy + rect.z - inset);
	float pointPCFRadius = max(0.5, 1.0 * (1.0 - currentDist / lightRange));
	return SampleShadowPCFIn(rect.w, uv, compareDepth, pointPCFRadius, resolution, bounds);
}
