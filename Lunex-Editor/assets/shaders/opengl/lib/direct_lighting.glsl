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

// (a lighting shader of the user goes here: Renderer/Style/StyleSource)
// @LNX_STYLE@
#ifdef LNX_STYLE
Surface StyledSurface(vec3 P, vec3 N, vec3 V, vec3 albedo, vec3 F0, float metallic, float roughness, float ao) {
	return Surface(P, N, V, albedo, F0, metallic, roughness, ao, gl_FragCoord.xy * LnxValues[0].w);
}
#endif

#ifdef LNX_STYLE_AMBIENT
// The same light from around, for the shader of the user
vec3 StyledAmbient(vec3 N, vec3 V, vec3 F0, vec3 albedo, float metallic, float roughness, float ao, vec3 fragPos) {
	vec3 around, reflected;
	vec2 brdf = texture(u_BRDFLUT, vec2(max(dot(N, V), EPSILON), roughness)).rg;
	if (u_UseIBL != 0) {
		float c = cos(u_IBLRotation), s = sin(u_IBLRotation);
		vec3 R = reflect(-V, N);
		around = texture(u_IrradianceMap, vec3(c * N.x - s * N.z, N.y, s * N.x + c * N.z)).rgb * u_IBLIntensity;
		reflected = textureLod(u_PrefilteredMap, vec3(c * R.x - s * R.z, R.y, s * R.x + c * R.z), roughness * MAX_REFLECTION_LOD).rgb * u_IBLIntensity;
	}
	else {
		around = mix(vec3(0.06, 0.05, 0.04), vec3(0.24, 0.3, 0.36), N.y * 0.5 + 0.5);
		reflected = around;
	}
	vec3 single = F0 * brdf.x + F90Of(F0) * brdf.y;
	float lost = 1.0 - (brdf.x + brdf.y);
	vec3 average = F0 + (F90Of(F0) - F0) / 21.0;
	reflected = reflected * single + lost * single * average / (1.0 - lost * average) * around;
	return LNX_STYLE_AMBIENT(StyledSurface(fragPos, N, V, albedo, F0, metallic, roughness, ao), around, reflected);
}
#endif

vec3 CalculateDirectLighting(vec3 N, vec3 V, vec3 F0, vec3 albedo, float metallic, float roughness, vec3 fragPos, float ao, float viewDepth,
                             vec3 sssColor, float sssAmount) {
	vec3 Lo = vec3(0.0);
	float NdotV = max(dot(N, V), EPSILON);
	
	uint firstLight;
	int lightCount = ClusterLights(fragPos, firstLight);   // only the lights that reach this cluster of the view
	g_DirectionalShadowFactor = 1.0;
	vec3 energy = SpecularEnergy(F0, roughness, NdotV);   // multiple scattering of the specular
#ifdef LNX_STYLE_LIGHT
	Surface styled = StyledSurface(fragPos, N, V, albedo, F0, metallic, roughness, ao);
#endif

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
#ifdef LNX_STYLE_LIGHT
			Lo += LNX_STYLE_LIGHT(styled, LightRay(b.L, light.Color.rgb * light.Color.a * b.Solid / PI, shadowFactor, AREA));
			continue;
#endif
			vec3 Le = light.Color.rgb * light.Color.a * shadowFactor;
			vec3 Hb = normalize(V + b.Ls);
			float NdotLs = max(dot(N, b.Ls), 0.0);
			vec3 Fb = F_Schlick(max(dot(V, Hb), 0.0), F0);
			Lo += (1.0 - Fb) * (1.0 - metallic) * albedo / PI * b.E * Le;
			if (NdotLs > 0.0) Lo += (g_Aniso > 0.0 ? AnisoDV(N, V, b.Ls, Hb, NdotV, NdotLs, max(dot(N, Hb), 0.0), b.SpecRough, g_Aniso, g_AnisoTangent) : D_GGX(max(dot(N, Hb), 0.0), b.SpecRough) * V_SmithGGXCorrelated(NdotV, NdotLs, b.SpecRough)) * Fb * b.Spec * NdotLs * Le;
			continue;
		}
		
		if (attenuation < EPSILON) continue;
#ifdef LNX_STYLE_LIGHT
		Lo += LNX_STYLE_LIGHT(styled, LightRay(L, radiance * attenuation / PI, shadowFactor, lightType));
		continue;
#endif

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
