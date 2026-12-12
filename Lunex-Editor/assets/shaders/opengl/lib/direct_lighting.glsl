// Light of every light on a surface (OpenGL): shadows, area lights, subsurface, layers
#include "pbr.glsl"
#include "shadows.glsl"
#include "lights.glsl"
#include "layers.glsl"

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
	
	uint firstLight;
	int lightCount = ClusterLights(fragPos, firstLight);   // only the lights that reach this cluster of the view
	g_DirectionalShadowFactor = 1.0;
	vec3 energy = SpecularEnergy(F0, roughness, NdotV);   // multiple scattering of the specular

	for (int k = 0; k < lightCount; k++) {
		int i = ClusterLight(firstLight, k);
		LightData light = u_Lights[i];
		int lightType = int(light.Position.w);
		
		vec3 L;
		vec3 radiance;
		float attenuation = 1.0;
		float lightRadius = 0.1;
		float shadowFactor = 1.0;
		bool castsShadows = light.Params.z > 0.5;
		int shadow = castsShadows ? FindShadowForLight(i) : -1;
		
		if (lightType == 0) {
			L = normalize(-light.Direction.xyz);
			radiance = light.Color.rgb * light.Color.a;
			lightRadius = 0.0;
			if (castsShadows) {
				shadowFactor = CalculateDirectionalShadowAtDepth(shadow, fragPos, N, viewDepth);
#ifdef LNX_CONTACT_SHADOWS
				// Small shadows the shadow map is too coarse for (the stage defines SunContactShadow)
				if (dot(N, L) > 0.0) shadowFactor *= SunContactShadow(fragPos, N, L);
#endif
				radiance *= DirectionalShadowTint(shadow, fragPos, N, viewDepth);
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
				shadowFactor = CalculatePointShadow(shadow, fragPos, N, light.Position.xyz);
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
				shadowFactor = CalculateSpotShadow(shadow, fragPos, N);
				radiance *= SpotShadowTint(shadow, fragPos, N);
			}
		} else if (lightType == 3) {
			// Emissive mesh (box area light)
			float range = light.Direction.w;
			if (distance(light.Position.xyz, fragPos) >= range) continue;
			BoxLight b = EvalBoxLight(fragPos, N, V, roughness, light.Position.xyz, light.Direction.xyz, light.Attenuation.xyz, light.Params.x, range);
			if (castsShadows) shadowFactor = CalculatePointShadow(shadow, fragPos, N, light.Position.xyz);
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
		vec3 spec = (g_Aniso > 0.0 ? AnisoDV(N, V, L, H, NdotV, NdotL, NdotH, roughness, g_Aniso, g_AnisoTangent) : D * V_term) * F * energy;
		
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
