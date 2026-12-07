// Light of the environment (OpenGL): irradiance and prefiltered cubemaps, the split-sum lookup table, and
// the ambient they give a surface. Needs: pbr.glsl
#include "pbr.glsl"

// ============ IBL SAMPLERS ============
layout (binding = 8) uniform samplerCube u_IrradianceMap;
layout (binding = 9) uniform samplerCube u_PrefilteredMap;
layout (binding = 10) uniform sampler2D u_BRDFLUT;

// ============ IBL UNIFORM ============
layout(std140, binding = 5) uniform IBLData {
	float u_IBLIntensity;
	float u_IBLRotation;
	int u_UseIBL;
	float _iblPadding;
};

// ============ IBL AMBIENT ============

vec3 CalculateIBLAmbient(vec3 N, vec3 V, vec3 F0, vec3 albedo, float metallic, float roughness, float ao) {
	float NdotV = max(dot(N, V), EPSILON);
	float cosR = cos(u_IBLRotation);
	float sinR = sin(u_IBLRotation);
	vec3 rotatedN = vec3(cosR * N.x - sinR * N.z, N.y, sinR * N.x + cosR * N.z);
	
	vec3 irradiance = texture(u_IrradianceMap, rotatedN).rgb;
	
	vec3 R = g_Aniso > 0.0 ? AnisoReflect(N, V, roughness, g_Aniso, g_AnisoTangent) : reflect(-V, N);
	vec3 rotatedR = vec3(cosR * R.x - sinR * R.z, R.y, sinR * R.x + cosR * R.z);

	float lod= roughness * MAX_REFLECTION_LOD;
	vec3 prefilteredColor = textureLod(u_PrefilteredMap, rotatedR, lod).rgb;
	// Split sum with the multiple scattering (Fdez-Aguera): what single scattering loses comes back as
	// irradiance, the diffuse gets what the specular left; the reflection dims in creases
	vec2 brdf = texture(u_BRDFLUT, vec2(NdotV, roughness)).rg;
	vec3 FssEss = F0 * brdf.x + F90Of(F0) * brdf.y;
	float Ems = 1.0 - (brdf.x + brdf.y);
	vec3 Favg = F0 + (F90Of(F0) - F0) / 21.0;
	vec3 FmsEms = Ems * FssEss * Favg / (1.0 - Ems * Favg);
	vec3 diffuseIBL = irradiance * albedo * max(1.0 - FssEss - FmsEms, vec3(0.0)) * (1.0 - metallic);
	vec3 specularIBL = prefilteredColor * FssEss + FmsEms * irradiance;

	return (diffuseIBL * ao + specularIBL * SpecularOcclusion(NdotV, ao, roughness)) * u_IBLIntensity;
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
