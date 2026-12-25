// Principled layers over the base surface: sheen and clear coat, for lights and the environment.
// Needs: pbr.glsl, ibl.glsl
#include "pbr.glsl"
#include "ibl.glsl"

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
		float Fc = (0.04 + 0.96 * pow(clamp(1.0 - NdotV, 0.0, 1.0), 5.0)) * g_CoatWeight;
		vec3 R = reflect(-V, N);
		vec3 rr = vec3(cosR * R.x - sinR * R.z, R.y, sinR * R.x + cosR * R.z);
		vec3 env = (u_UseIBL != 0) ? textureLod(u_PrefilteredMap, rr, cr * MAX_REFLECTION_LOD).rgb * u_IBLIntensity : vec3(0.35);
		result = result * (1.0 - Fc) * mix(vec3(1.0), g_CoatTint, g_CoatWeight) + env * Fc * ao;
	}
	return result;
}
