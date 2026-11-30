#version 450 core

/**
 * Deferred Rendering - Lighting Pass
 * 
 * Full-screen quad that reads G-Buffer textures and computes PBR lighting.
 * Produces the final HDR image with tone mapping and gamma correction.
 * 
 * G-Buffer inputs:
 *   gAlbedoMetallic   (sampler2D, slot 0):  Albedo.rgb + Metallic
 *   gNormalRoughness  (sampler2D, slot 1):  Normal.xyz + Roughness
 *   gEmissionAO       (sampler2D, slot 2):  Emission.rgb + AO
 *   gPositionSpecular (sampler2D, slot 3):  Position.xyz + Specular
 *   gDepth            (sampler2D, slot 4):  Depth buffer
 */

#ifdef VERTEX

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec2 a_TexCoords;

layout(location = 0) out vec2 v_TexCoords;

void main() {
	v_TexCoords = a_TexCoords;
	gl_Position = vec4(a_Position, 1.0);
}

#elif defined(FRAGMENT)

layout(location = 0) out vec4 FragColor;

layout(location = 0) in vec2 v_TexCoords;

// ============ G-BUFFER SAMPLERS ============
layout (binding = 0) uniform sampler2D gAlbedoMetallic;
layout (binding = 1) uniform sampler2D gNormalRoughness;
layout (binding = 2) uniform sampler2D gEmissionAO;
layout (binding = 3) uniform sampler2D gPositionSpecular;
layout (binding = 4) uniform sampler2D gDepth;
layout (binding = 5) uniform sampler2D gSubsurface;   // color.rgb + amount
layout (binding = 6) uniform sampler2D gCoatSheen;    // coat, coat roughness, sheen, sheen roughness
layout (binding = 7) uniform sampler2D gAnisotropy;   // tangent * 0.5 + 0.5, amount

// ============ CAMERA UBO ============
layout(std140, binding = 0) uniform Camera {
	mat4 u_ViewProjection;
	mat4 u_View;
	mat4 u_Projection;
	vec3 u_ViewPos;
	float _cameraPad;
};

// Direction from a surface point to the viewer (orthographic cameras: the same for every point)
vec3 ViewDirection(vec3 p) {
	return u_Projection[3][3] > 0.5 ? normalize(vec3(u_View[0][2], u_View[1][2], u_View[2][2])) : normalize(u_ViewPos - p);
}

// ============ LIGHTING SYSTEM (SSBO) ============
#define MAX_LIGHTS 10000

struct LightData {
	vec4 Position;
	vec4 Direction;
	vec4 Color;
	vec4 Params;
	vec4 Attenuation;
};

layout(std430, binding = 3) buffer Lights {
	int u_NumLights;
	float _padding3;
	float _padding4;
	float _padding5;
	LightData u_Lights[];
};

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
	float _pad2;
	float _pad3;
};

struct ShadowLightData {
	mat4 ViewProjection[6];
	vec4 ShadowParams;
	vec4 ShadowParams2;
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
	ShadowLightData u_Shadows[MAX_SHADOW_LIGHTS];
};

// ============ IBL SAMPLERS ============
layout (binding = 8) uniform samplerCube u_IrradianceMap;
layout (binding = 9) uniform samplerCube u_PrefilteredMap;
layout (binding = 10) uniform sampler2D u_BRDFLUT;

// ============ SHADOW ATLAS SAMPLER ============
layout (binding = 11) uniform sampler2DArrayShadow u_ShadowAtlas;

// ============ IBL UNIFORM ============
layout(std140, binding = 5) uniform IBLData {
	float u_IBLIntensity;
	float u_IBLRotation;
	int u_UseIBL;
	float _iblPadding;
};

// ============ POST-PROCESSING ============
layout(std140, binding = 6) uniform PostProcessControl {
	int u_SkipToneMapGamma;  // 1 = output linear HDR (post-process will handle it)
	float _ppPad1;
	float _ppPad2;
	float _ppPad3;
};

// ============ CONSTANTS ============
const float PI = 3.14159265359;
const float EPSILON = 0.00001;
const float MIN_DIELECTRIC_F0 = 0.04;
const float MAX_REFLECTION_LOD = 4.0;
const float LIGHT_FALLOFF_BIAS = 0.0001;

// ============ PBR FUNCTIONS ============

float D_GGX(float NdotH, float roughness) {
	float a = roughness * roughness;
	float a2 = a * a;
	float NdotH2 = NdotH * NdotH;
	float nom = a2;
	float denom = (NdotH2 * (a2 - 1.0) + 1.0);
	denom = PI * denom * denom;
	return nom / max(denom, EPSILON);
}

float V_SmithGGXCorrelated(float NdotV, float NdotL, float roughness) {
	float a = roughness * roughness;
	float a2 = a * a;
	float lambdaV = NdotL * sqrt(NdotV * NdotV * (1.0 - a2) + a2);
	float lambdaL = NdotV * sqrt(NdotL * NdotL * (1.0 - a2) + a2);
	return 0.5 / max(lambdaV + lambdaL, EPSILON);
}

vec3 F_Schlick(float cosTheta, vec3 F0) {
	float f = pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
	return F0 + (1.0 - F0) * f;
}

vec3 F_SchlickRoughness(float cosTheta, vec3 F0, float roughness) {
	return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

float Diffuse_Burley(float NdotV, float NdotL, float LdotH, float roughness) {
	float f90 = 0.5 + 2.0 * LdotH * LdotH * roughness;
	float lightScatter = 1.0 + (f90 - 1.0) * pow(1.0 - NdotL, 5.0);
	float viewScatter = 1.0 + (f90 - 1.0) * pow(1.0 - NdotV, 5.0);
	return lightScatter * viewScatter / PI;
}

float g_Aniso = 0.0;
vec3 g_AnisoTangent = vec3(1.0, 0.0, 0.0);
// Anisotropic GGX (Burley): highlight stretched along T. Returns D * V
float AnisoDV(vec3 N, vec3 V, vec3 L, vec3 H, float NdotV, float NdotL, float NdotH, float roughness, float aniso, vec3 T) {
	vec3 B = cross(N, T);
	float a = roughness * roughness;
	float aspect = sqrt(1.0 - 0.9 * aniso);
	float ax = max(a / aspect, 0.002), ay = max(a * aspect, 0.002);
	float TdotH = dot(T, H), BdotH = dot(B, H);
	float f = TdotH * TdotH / (ax * ax) + BdotH * BdotH / (ay * ay) + NdotH * NdotH;
	float D = 1.0 / (PI * ax * ay * f * f);
	float lv = NdotL * length(vec3(ax * dot(T, V), ay * dot(B, V), NdotV));
	float ll = NdotV * length(vec3(ax * dot(T, L), ay * dot(B, L), NdotL));
	return D * 0.5 / max(lv + ll, 1e-5);
}
// Reflection of the environment: normal bent so that it stretches across the tangent
vec3 AnisoReflect(vec3 N, vec3 V, float roughness, float aniso, vec3 T) {
	vec3 B = cross(N, T);
	vec3 bent = cross(cross(B, V), B);
	float k = aniso * clamp(5.0 * roughness, 0.0, 1.0) * 0.85;
	return reflect(-V, dot(bent, bent) > 1e-6 ? normalize(mix(N, normalize(bent), k)) : N);
}

// Box area light (emissive meshes). E: irradiance per unit radiance at P (horizon aware); specular through
// the representative point on the box nearest to the reflection ray (GGX widened to the light's size)
struct BoxLight { vec3 L; vec3 Ls; float E; float Spec; float SpecRough; float Size; float Distance; };
BoxLight EvalBoxLight(vec3 P, vec3 N, vec3 V, float roughness, vec3 C, vec3 ax, vec3 ay, float hz, float range) {
	BoxLight b;
	float hx = length(ax), hy = length(ay);
	vec3 ux = ax / hx, uy = ay / hy, uz = cross(ux, uy);
	vec3 d = C - P;
	float d2 = max(dot(d, d), 1e-4);
	float dist = sqrt(d2);
	b.L = d / dist;
	b.Distance = dist;
	// Area of the box seen from P, then its solid angle (saturates to a full hemisphere)
	float A = 4.0 * (hx * hy * abs(dot(b.L, uz)) + hy * hz * abs(dot(b.L, ux)) + hz * hx * abs(dot(b.L, uy)));
	float x = dist / max(range, 1e-3);
	float window = clamp(1.0 - x * x * x * x, 0.0, 1.0);
	window *= window;
	float solid = A / (d2 + A / PI);
	float s = sqrt(clamp(solid / PI, 0.0, 1.0));
	b.Size = sqrt(A / PI);
	b.E = solid * window * pow(clamp((dot(N, b.L) + s) / (1.0 + s), 0.0, 1.0), 1.0 + s);
	vec3 R = reflect(-V, N);
	vec3 q = R * max(dot(d, R), 0.0) - d;
	q = ux * clamp(dot(q, ux), -hx, hx) + uy * clamp(dot(q, uy), -hy, hy) + uz * clamp(dot(q, uz), -hz, hz);
	vec3 ls = d + q;
	float ds = max(length(ls), 1e-3);
	b.Ls = ls / ds;
	float a = roughness * roughness;
	float aw = clamp(a + b.Size / (2.0 * ds), 1e-3, 1.0);
	b.Spec = solid * window * (a / aw) * (a / aw);
	b.SpecRough = roughness;
	return b;
}

// ============ ATTENUATION ============

float GetPhysicalAttenuation(float distance, float range) {
	if (range <= 0.0) return 1.0;
	float attenuation = 1.0 / max(distance * distance + LIGHT_FALLOFF_BIAS, EPSILON);
	float distRatio = min(distance / range, 1.0);
	float window = pow(max(1.0 - pow(distRatio, 4.0), 0.0), 2.0);
	return attenuation * window;
}

float GetSpotAttenuation(vec3 L, vec3 spotDir, float innerCone, float outerCone) {
	float cosAngle = dot(-L, spotDir);
	float epsilon_val = max(innerCone - outerCone, EPSILON);
	float intensity = clamp((cosAngle - outerCone) / epsilon_val, 0.0, 1.0);
	return intensity * intensity * (3.0 - 2.0 * intensity);
}

vec3 GetLightIntensity(vec3 color, float intensity, float distance, float radius) {
	float energyScale = 1.0 / max(radius * radius, 1.0);
	return color * intensity * energyScale;
}

float GetSoftShadow(vec3 L, float NdotL, float lightRadius) {
	float softness = lightRadius * (1.0 - NdotL);
	return smoothstep(-softness, softness, NdotL);
}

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
float SampleShadowPCF(float layer, vec2 uv, float compareDepth, float radius, float resolution) {
	if (u_ShadowFilterMode == 0 || radius <= 0.0) {
		return texture(u_ShadowAtlas, vec4(uv, layer, compareDepth));
	}
	float texelSize = 1.0 / resolution;
	float angle = ShadowNoise(gl_FragCoord.xy) * 6.2831853;
	float s = sin(angle), c = cos(angle);
	mat2 rot = mat2(c, s, -s, c);
	float shadow = 0.0;
	for (int i = 0; i < 16; i++) {
		vec2 offset = rot * poissonDisk[i] * radius * texelSize;
		shadow += texture(u_ShadowAtlas, vec4(uv + offset, layer, compareDepth));
	}
	return shadow / 16.0;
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
	ShadowLightData sd = u_Shadows[shadowIndex];
	int count = clamp(u_CSMCascadeCount, 1, MAX_SHADOW_CASCADES);
	int cascade = count - 1;
	for (int c = 0; c < count; c++) { if (viewDepth < u_Cascades[c].SplitDepth) { cascade = c; break; } }
	float texelWorld = max(u_Cascades[cascade].TexelWorldSize, 1e-4);
	vec4 lp = sd.ViewProjection[cascade] * vec4(fragPos + normal * texelWorld * 3.0, 1.0);
	return SampleShadowTint(sd.ShadowParams.z + float(cascade), lp.xyz / lp.w * 0.5 + 0.5);
}

vec3 SpotShadowTint(int shadowIndex, vec3 fragPos, vec3 normal) {
	if (shadowIndex < 0 || shadowIndex >= u_NumShadowLights) return vec3(1.0);
	ShadowLightData sd = u_Shadows[shadowIndex];
	vec4 lp = sd.ViewProjection[0] * vec4(fragPos + normal * sd.ShadowParams.y, 1.0);
	return SampleShadowTint(sd.ShadowParams.z, lp.xyz / lp.w * 0.5 + 0.5);
}

int FindShadowForLight(int lightIndex) {
	for (int s = 0; s < u_NumShadowLights && s < MAX_SHADOW_LIGHTS; s++) {
		if (int(u_Shadows[s].ShadowParams2.z + 0.5) == lightIndex) return s;
	}
	return -1;
}

// One cascade lookup. Bias and filter size are expressed in world units through the
// cascade's texel size, so the shadow looks the same on both sides of a cascade split.
float SampleCascade(ShadowLightData sd, int cascade, vec3 fragPos, vec3 normal) {
	float texelWorld = max(u_Cascades[cascade].TexelWorldSize, 1e-4);
	vec3 biasedPos = fragPos + normal * max(sd.ShadowParams.y, texelWorld * 1.5);
	vec4 lightSpacePos = sd.ViewProjection[cascade] * vec4(biasedPos, 1.0);
	vec3 projCoords = lightSpacePos.xyz / lightSpacePos.w * 0.5 + 0.5;
	if (projCoords.x < 0.0 || projCoords.x > 1.0 || projCoords.y < 0.0 || projCoords.y > 1.0 || projCoords.z > 1.0)
		return 1.0;

	float compareDepth = clamp(projCoords.z - sd.ShadowParams.x * 0.25, 0.0, 1.0);
	float radiusTexels = clamp(u_ShadowSoftness / texelWorld, 1.0, 12.0);
	return SampleShadowPCF(sd.ShadowParams.z + float(cascade), projCoords.xy, compareDepth, radiusTexels, sd.ShadowParams2.w);
}

float CalculateDirectionalShadowAtDepth(int shadowIndex, vec3 fragPos, vec3 normal, float viewDepth) {
	if (shadowIndex < 0 || shadowIndex >= u_NumShadowLights) return 1.0;
	if (viewDepth > u_MaxShadowDistance) return 1.0;

	ShadowLightData sd = u_Shadows[shadowIndex];
	int count = clamp(u_CSMCascadeCount, 1, MAX_SHADOW_CASCADES);

	int cascade = count - 1;
	for (int c = 0; c < count; c++) {
		if (viewDepth < u_Cascades[c].SplitDepth) { cascade = c; break; }
	}

	float shadow = SampleCascade(sd, cascade, fragPos, normal);

	// Blend into the next cascade over the last 15% of this one (no visible seam)
	if (cascade < count - 1) {
		float start = (cascade == 0) ? 0.0 : u_Cascades[cascade - 1].SplitDepth;
		float end = u_Cascades[cascade].SplitDepth;
		float blendStart = mix(start, end, 0.85);
		float t = clamp((viewDepth - blendStart) / max(end - blendStart, 1e-4), 0.0, 1.0);
		if (t > 0.0) shadow = mix(shadow, SampleCascade(sd, cascade + 1, fragPos, normal), t);
	}

	// Fade out towards the max shadow distance instead of cutting off
	// Inside the last cascade (orthographic views shadow a slab far from the eye: not 85% of the max)
	float lastStart = count > 1 ? u_Cascades[count - 2].SplitDepth : 0.0;
	float fadeStart = mix(lastStart, u_MaxShadowDistance, 0.7);
	shadow = mix(shadow, 1.0, clamp((viewDepth - fadeStart) / max(u_MaxShadowDistance - fadeStart, 1e-4), 0.0, 1.0));
	return shadow;
}

float CalculateDirectionalShadow(int shadowIndex, vec3 fragPos, vec3 normal, float viewDepth) {
	return CalculateDirectionalShadowAtDepth(shadowIndex, fragPos, normal, viewDepth);
}

float CalculateSpotShadow(int shadowIndex, vec3 fragPos, vec3 normal) {
	if (shadowIndex < 0 || shadowIndex >= u_NumShadowLights) return 1.0;
	
	ShadowLightData sd = u_Shadows[shadowIndex];
	float layer = sd.ShadowParams.z;
	float bias = sd.ShadowParams.x;
	float normalBias = sd.ShadowParams.y;
	float pcfRadius = sd.ShadowParams2.y;
	float resolution = sd.ShadowParams2.w;
	
	vec3 biasedPos = fragPos + normal * normalBias;
	vec4 lightSpacePos = sd.ViewProjection[0] * vec4(biasedPos, 1.0);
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
	
	ShadowLightData sd = u_Shadows[shadowIndex];
	float firstLayer = sd.ShadowParams.z;
	float bias = sd.ShadowParams.x;
	float normalBias = sd.ShadowParams.y;
	float lightRange = sd.ShadowParams2.x;
	float resolution = sd.ShadowParams2.w;
	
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
	vec4 lightSpacePos = sd.ViewProjection[face] * vec4(biasedFrag, 1.0);
	vec3 projCoords = lightSpacePos.xyz / lightSpacePos.w;
	projCoords = projCoords * 0.5 + 0.5;
	
	// Faces are rendered a little wider than 90 degrees: the filter stays inside
	
	// Compare using linear depth (matches gl_FragDepth = dist/range in depth shader)
	float normalizedDist = biasedDist / lightRange;
	float adaptiveBias = bias * mix(0.2, 1.5, currentDist / lightRange);
	float compareDepth = clamp(normalizedDist - adaptiveBias, 0.0, 1.0);
	
	float layer = firstLayer + float(face);
	float pointPCFRadius = max(0.5, 1.0 * (1.0 - currentDist / lightRange));
	return SampleShadowPCF(layer, projCoords.xy, compareDepth, pointPCFRadius, resolution);
}


// ============ COAT / SHEEN (Principled BSDF layers) ============
float g_CoatWeight = 0.0, g_CoatRoughness = 0.03, g_SheenWeight = 0.0, g_SheenRoughness = 0.5;
vec3 g_CoatTint = vec3(1.0), g_SheenTint = vec3(1.0), g_SpecularTint = vec3(1.0);

// Charlie sheen distribution + Neubelt visibility (Estevez & Kulla)
float D_Charlie(float roughness, float NdotH) {
	float a = max(roughness * roughness, 1e-3);
	float invR = 1.0 / a;
	float sin2h = max(1.0 - NdotH * NdotH, 0.0078125);
	return (2.0 + invR) * pow(sin2h, invR * 0.5) / (2.0 * PI);
}
float V_Neubelt(float NdotV, float NdotL) {
	return clamp(1.0 / (4.0 * (NdotL + NdotV - NdotL * NdotV)), 0.0, 1.0);
}

// Direct light: sheen on top of the base, then a clear coat (GGX, IOR 1.5) that attenuates what is below
vec3 LayerLobes(vec3 base, float NdotV, float NdotL, float NdotH, float VdotH) {
	vec3 result = base;
	if (g_SheenWeight > 0.0) {
		vec3 sheen = g_SheenTint * g_SheenWeight * D_Charlie(g_SheenRoughness, NdotH) * V_Neubelt(NdotV, NdotL);
		result = result * (1.0 - g_SheenWeight * 0.2) + sheen;
	}
	if (g_CoatWeight > 0.0) {
		float cr = max(g_CoatRoughness, 0.03);
		float Fc = F_Schlick(VdotH, vec3(0.04)).x * g_CoatWeight;
		float coat = D_GGX(NdotH, cr) * V_SmithGGXCorrelated(NdotV, NdotL, cr) * Fc;
		result = result * (1.0 - Fc) * mix(vec3(1.0), g_CoatTint, g_CoatWeight) + vec3(coat);
	}
	return result;
}

// Environment light for the same layers
vec3 LayerAmbient(vec3 base, vec3 N, vec3 V, float ao) {
	if (g_SheenWeight <= 0.0 && g_CoatWeight <= 0.0) return base;
	float NdotV = max(dot(N, V), 1e-4);
	float cosR = cos(u_IBLRotation), sinR = sin(u_IBLRotation);
	vec3 result = base;
	if (g_SheenWeight > 0.0) {
		vec3 rn = vec3(cosR * N.x - sinR * N.z, N.y, sinR * N.x + cosR * N.z);
		vec3 irr = (u_UseIBL != 0) ? texture(u_IrradianceMap, rn).rgb * u_IBLIntensity : vec3(0.35);
		result = result * (1.0 - g_SheenWeight * 0.2) + irr * g_SheenTint * g_SheenWeight * 0.2 * ao;
	}
	if (g_CoatWeight > 0.0) {
		float cr = max(g_CoatRoughness, 0.03);
		float Fc = (0.04 + 0.96 * pow(1.0 - NdotV, 5.0)) * g_CoatWeight;
		vec3 R = reflect(-V, N);
		vec3 rr = vec3(cosR * R.x - sinR * R.z, R.y, sinR * R.x + cosR * R.z);
		vec3 env = (u_UseIBL != 0) ? textureLod(u_PrefilteredMap, rr, cr * MAX_REFLECTION_LOD).rgb * u_IBLIntensity : vec3(0.35);
		result = result * (1.0 - Fc) * mix(vec3(1.0), g_CoatTint, g_CoatWeight) + env * Fc * ao;
	}
	return result;
}

// ============ SUBSURFACE SCATTERING (approximate) ============
// Wrap diffuse lets light bleed past the terminator; the transmission term
// (Barre-Brisebois/Bouchard "fast translucency") lights thin parts from behind.
const float SSS_WRAP = 0.5;
const float SSS_DISTORTION = 0.25;
const float SSS_POWER = 3.0;
const float SSS_SCALE = 1.5;

vec3 SubsurfaceLighting(vec3 N, vec3 V, vec3 L, vec3 albedo, vec3 sssColor, float sssAmount,
                        vec3 radiance, float shadowFactor) {
	float NdotLraw = dot(N, L);
	float wrap = clamp((NdotLraw + SSS_WRAP) / (1.0 + SSS_WRAP), 0.0, 1.0);
	// extra diffuse beyond plain Lambert, tinted by the scatter color
	vec3 wrapTerm = sssColor * albedo * max(wrap - max(NdotLraw, 0.0), 0.0) / PI * shadowFactor;

	vec3 Ht = normalize(L + N * SSS_DISTORTION);
	float back = pow(clamp(dot(V, -Ht), 0.0, 1.0), SSS_POWER) * SSS_SCALE;
	// shadows only partially block transmitted light (it travels through the object)
	vec3 transmission = sssColor * albedo * back * mix(0.35, 1.0, shadowFactor);

	return (wrapTerm + transmission) * radiance * sssAmount;
}

// ============ DIRECT LIGHTING ============

float g_DirectionalShadowFactor = 1.0;

vec3 CalculateDirectLighting(vec3 N, vec3 V, vec3 F0, vec3 albedo, float metallic, float roughness, vec3 fragPos, float ao, float viewDepth,
                             vec3 sssColor, float sssAmount) {
	vec3 Lo = vec3(0.0);
	float NdotV = max(dot(N, V), EPSILON);
	
	int lightCount = min(u_NumLights, MAX_LIGHTS);
	g_DirectionalShadowFactor = 1.0;
	
	
	for (int i = 0; i < lightCount; i++) {
		LightData light = u_Lights[i];
		int lightType = int(light.Position.w);
		
		vec3 L;
		vec3 radiance;
		float attenuation = 1.0;
		float lightRadius = 0.1;
		float shadowFactor = 1.0;
		bool castsShadows = light.Params.z > 0.5;
		
		if (lightType == 0) {
			L = normalize(-light.Direction.xyz);
			radiance = light.Color.rgb * light.Color.a;
			lightRadius = 0.0;
			if (castsShadows) {
				shadowFactor = CalculateDirectionalShadow(FindShadowForLight(i), fragPos, N, viewDepth);
				radiance *= DirectionalShadowTint(FindShadowForLight(i), fragPos, N, viewDepth);
				g_DirectionalShadowFactor = min(g_DirectionalShadowFactor, shadowFactor);
			}
		} else if (lightType == 1) {
			vec3 lightVec = light.Position.xyz - fragPos;
			float distance = length(lightVec);
			L = lightVec / max(distance, EPSILON);
			float range = light.Direction.w;
			if (range > 0.0 && distance > range) continue;
			attenuation = GetPhysicalAttenuation(distance, range);
			radiance = GetLightIntensity(light.Color.rgb, light.Color.a, distance, max(range * 0.1, 0.1));
			lightRadius = max(range * 0.05, 0.05);
			if (castsShadows) {
				shadowFactor = CalculatePointShadow(FindShadowForLight(i), fragPos, N, light.Position.xyz);
			}
		} else if (lightType == 2) {
			vec3 lightVec = light.Position.xyz - fragPos;
			float distance = length(lightVec);
			L = lightVec / max(distance, EPSILON);
			float range = light.Direction.w;
			if (range > 0.0 && distance > range) continue;
			attenuation = GetPhysicalAttenuation(distance, range);
			vec3 spotDir = normalize(light.Direction.xyz);
			float spotAtten = GetSpotAttenuation(L, spotDir, light.Params.x, light.Params.y);
			attenuation *= spotAtten;
			if (attenuation < EPSILON) continue;
			radiance = GetLightIntensity(light.Color.rgb, light.Color.a, distance, max(range * 0.1, 0.1));
			lightRadius = max(range * 0.08, 0.08);
			if (castsShadows) {
				shadowFactor = CalculateSpotShadow(FindShadowForLight(i), fragPos, N);
				radiance *= SpotShadowTint(FindShadowForLight(i), fragPos, N);
			}
		} else if (lightType == 3) {
			// Emissive mesh (box area light)
			float range = light.Direction.w;
			if (distance(light.Position.xyz, fragPos) >= range) continue;
			BoxLight b = EvalBoxLight(fragPos, N, V, roughness, light.Position.xyz, light.Direction.xyz, light.Attenuation.xyz, light.Params.x, range);
			if (castsShadows) shadowFactor = CalculatePointShadow(FindShadowForLight(i), fragPos, N, light.Position.xyz);
			vec3 Le = light.Color.rgb * light.Color.a * shadowFactor;
			vec3 Hb = normalize(V + b.Ls);
			float NdotLs = max(dot(N, b.Ls), 0.0);
			vec3 Fb = F_Schlick(max(dot(V, Hb), 0.0), F0);
			Lo += (1.0 - Fb) * (1.0 - metallic) * albedo / PI * b.E * Le;
			if (NdotLs > 0.0) Lo += (g_Aniso > 0.0 ? AnisoDV(N, V, b.Ls, Hb, NdotV, NdotLs, max(dot(N, Hb), 0.0), b.SpecRough, g_Aniso, g_AnisoTangent) : D_GGX(max(dot(N, Hb), 0.0), b.SpecRough) * V_SmithGGXCorrelated(NdotV, NdotLs, b.SpecRough)) * Fb * b.Spec * NdotLs * Le;
			continue;
		}
		
		if (attenuation < EPSILON) continue;

		if (sssAmount > 0.0) {
			Lo += SubsurfaceLighting(N, V, L, albedo * (1.0 - metallic), sssColor, sssAmount,
			                         radiance * attenuation, shadowFactor) * mix(1.0, ao, 0.5);
		}

		vec3 H = normalize(V + L);
		float NdotL = max(dot(N, L), 0.0);
		float NdotH = max(dot(N, H), 0.0);
		float VdotH = max(dot(V, H), 0.0);
		float LdotH = max(dot(L, H), 0.0);
		
		if (NdotL < EPSILON) continue;
		
		float softFactor = GetSoftShadow(L, NdotL, lightRadius);
		shadowFactor *= softFactor;
		
		float D = D_GGX(NdotH, roughness);
		float V_term = V_SmithGGXCorrelated(NdotV, NdotL, roughness);
		vec3 F = F_Schlick(VdotH, F0);
		vec3 spec = (g_Aniso > 0.0 ? AnisoDV(N, V, L, H, NdotV, NdotL, NdotH, roughness, g_Aniso, g_AnisoTangent) : D * V_term) * F;
		
		vec3 kS = F;
		vec3 kD = (1.0 - kS) * (1.0 - metallic);
		float burley = Diffuse_Burley(NdotV, NdotL, LdotH, roughness);
		vec3 diffuse = kD * albedo * burley;
		
		float microOcclusion = mix(1.0, ao, 0.5);
		radiance *= attenuation * shadowFactor;
		Lo += LayerLobes(diffuse + spec, NdotV, NdotL, NdotH, VdotH) * radiance * NdotL * microOcclusion;
	}
	
	return Lo;
}

// ============ IBL AMBIENT ============

vec3 CalculateIBLAmbient(vec3 N, vec3 V, vec3 F0, vec3 albedo, float metallic, float roughness, float ao) {
	float NdotV = max(dot(N, V), EPSILON);
	vec3 F = F_SchlickRoughness(NdotV, F0, roughness);
	vec3 kS = F;
	vec3 kD = (1.0 - kS) * (1.0 - metallic);
	
	float cosR = cos(u_IBLRotation);
	float sinR = sin(u_IBLRotation);
	vec3 rotatedN = vec3(cosR * N.x - sinR * N.z, N.y, sinR * N.x + cosR * N.z);
	
	vec3 irradiance = texture(u_IrradianceMap, rotatedN).rgb;
	vec3 diffuseIBL = irradiance * albedo * kD;
	
	vec3 R = g_Aniso > 0.0 ? AnisoReflect(N, V, roughness, g_Aniso, g_AnisoTangent) : reflect(-V, N);
	vec3 rotatedR = vec3(cosR * R.x - sinR * R.z, R.y, sinR * R.x + cosR * R.z);

	float lod= roughness * MAX_REFLECTION_LOD;
	vec3 prefilteredColor = textureLod(u_PrefilteredMap, rotatedR, lod).rgb;
	vec2 brdf = texture(u_BRDFLUT, vec2(NdotV, roughness)).rg;
	vec3 specularIBL = prefilteredColor * (F * brdf.x + brdf.y);
	
	return (diffuseIBL + specularIBL) * u_IBLIntensity * ao;
}

vec3 CalculateFallbackAmbient(vec3 N, vec3 V, vec3 F0, vec3 albedo, float metallic, float roughness, float ao) {
	float NdotV = max(dot(N, V), EPSILON);
	vec3 F = F_SchlickRoughness(NdotV, F0, roughness);
	vec3 kS = F;
	vec3 kD = (1.0 - kS) * (1.0 - metallic);
	
	float skyFactor = N.y * 0.5 + 0.5;
	vec3 skyColor = vec3(0.4, 0.5, 0.6) * 0.6;
	vec3 groundColor = vec3(0.3, 0.25, 0.2) * 0.2;
	vec3 hemisphereLight = mix(groundColor, skyColor, skyFactor);
	
	vec3 ambientDiffuse = albedo * kD * hemisphereLight * ao;
	
	vec3 R = reflect(-V, N);
	float horizonFade = pow(max(R.y, 0.0), 0.5);
	vec3 ambientSpecular = F * mix(groundColor, skyColor, horizonFade) * (1.0 - roughness) * ao * 0.1;
	
	return (ambientDiffuse + ambientSpecular) * 1.2;
}

// ============ TONE MAPPING ============

vec3 ACESFilm(vec3 x) {
	float a = 2.51;
	float b = 0.03;
	float c = 2.43;
	float d = 0.59;
	float e = 0.14;
	return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

// ============ MAIN ============

void main() {
	// Sample G-Buffer
	vec4 albedoMetallic  = texture(gAlbedoMetallic,   v_TexCoords);
	vec4 normalRoughness = texture(gNormalRoughness,   v_TexCoords);
	vec4 emissionAO      = texture(gEmissionAO,        v_TexCoords);
	vec4 positionSpecular = texture(gPositionSpecular, v_TexCoords);
	float depthSample    = texture(gDepth,             v_TexCoords).r;
	
	// Early out for sky pixels (nothing was written to G-Buffer)
	if (depthSample >= 1.0) {
		discard;
	}
	
	// Unpack G-Buffer
	vec3 albedo   = albedoMetallic.rgb;
	float metallic = albedoMetallic.a;
	
	vec3 N        = normalize(normalRoughness.rgb * 2.0 - 1.0);  // Decode from [0,1] back to [-1,1]
	float roughness = normalRoughness.a;
	
	vec3 emission = emissionAO.rgb;
	float ao      = emissionAO.a;
	
	vec3 fragPos  = positionSpecular.rgb;
	float specular = positionSpecular.a;
	
	// Compute view depth (for CSM cascade selection)
	// (clip.w is 1 in orthographic views: use the real view-space depth)
	float viewDepth = -(u_View * vec4(fragPos, 1.0)).z;
	
	// PBR Lighting
	vec3 V = ViewDirection(fragPos);
	
	vec3 F0 = vec3(MIN_DIELECTRIC_F0 * specular * 2.0);
	F0 = mix(F0, albedo, metallic);
	
	vec4 subsurface = texture(gSubsurface, v_TexCoords);
	vec4 coatSheen = texture(gCoatSheen, v_TexCoords);
	g_CoatWeight = coatSheen.r; g_CoatRoughness = coatSheen.g;
	g_SheenWeight = coatSheen.b; g_SheenRoughness = coatSheen.a;
	vec4 anisotropy = texture(gAnisotropy, v_TexCoords);
	g_Aniso = anisotropy.a > 0.004 ? anisotropy.a : 0.0;
	if (g_Aniso > 0.0) {
		vec3 t = anisotropy.rgb * 2.0 - 1.0;
		t -= N * dot(N, t);
		g_AnisoTangent = dot(t, t) > 1e-4 ? normalize(t) : normalize(cross(N, abs(N.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
	}
	vec3 directLighting = CalculateDirectLighting(N, V, F0, albedo, metallic, roughness, fragPos, ao, viewDepth,
	                                              subsurface.rgb, subsurface.a);
	
	vec3 ambient;
	if (u_UseIBL != 0) {
		ambient = CalculateIBLAmbient(N, V, F0, albedo, metallic, roughness, ao);
	} else {
		ambient = CalculateFallbackAmbient(N, V, F0, albedo, metallic, roughness, ao);
	}
	ambient = LayerAmbient(ambient, N, V, ao);
	
	// Emission contribution
	vec3 emissiveContribution = vec3(0.0);
	float emissiveLuminance = dot(emission, vec3(0.2126, 0.7152, 0.0722));
	if (emissiveLuminance > EPSILON) {
		vec3 emissiveLight = emission * 0.3;
		float upwardBias = max(dot(N, vec3(0.0, 1.0, 0.0)), 0.0) * 0.5 + 0.5;
		float kD = (1.0 - metallic);
		emissiveContribution = albedo * emissiveLight * kD * upwardBias * ao;
	}
	
	// Shadow modulation on ambient
	if (u_NumShadowLights > 0 && g_DirectionalShadowFactor < 1.0) {
		float ambientShadow = mix(0.35, 1.0, g_DirectionalShadowFactor);
		ambient *= ambientShadow;
	}
	
	vec3 color = ambient + directLighting + emission + emissiveContribution;
	
	// Sky tinting
	if (u_SkyTintStrength > 0.0 && u_NumShadowLights > 0) {
		vec3 skyColor;
		if (u_UseIBL != 0) {
			skyColor = texture(u_IrradianceMap, vec3(0.0, 1.0, 0.0)).rgb * u_IBLIntensity;
		} else {
			skyColor = vec3(0.4, 0.5, 0.7);
		}
		float luminanceDirect = dot(directLighting, vec3(0.2126, 0.7152, 0.0722));
		float luminanceAmbient = dot(ambient, vec3(0.2126, 0.7152, 0.0722));
		float shadowAmount = 1.0 - clamp(luminanceDirect / max(luminanceAmbient + luminanceDirect, 0.001), 0.0, 1.0);
		color += skyColor * u_SkyTintStrength * shadowAmount * albedo;
	}
	
	// Tone mapping + gamma (skip if post-processing will handle it)
	if (u_SkipToneMapGamma == 0) {
		color = ACESFilm(color);
		color = pow(color, vec3(1.0 / 2.2));
	}
	
	// Alpha = emitted part of the pixel (bloom source mask)
	float emitted = max(emission.r, max(emission.g, emission.b)) / max(max(color.r, max(color.g, color.b)), 1e-4);
	FragColor = vec4(color, u_SkipToneMapGamma != 0 ? clamp(emitted, 0.0, 1.0) : 1.0);
}

#endif
