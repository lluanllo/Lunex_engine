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

// ============ POST-PROCESSING ============
layout(std140, binding = 6) uniform PostProcessControl {
	int u_SkipToneMapGamma;  // 1 = output linear HDR (post-process will handle it)
	float u_ContactLength;    // contact shadows (lib/contact_shadow.glsl): ray length in world units, 0 = off
	float u_ContactThickness; // thickness given to what the depth buffer shows (world)
	float u_ContactStrength;  // below 0: the same, and thin things count as thick
};


// ============ LIGHTING LIBRARY ============
#include "../lib/contact_shadow.glsl"
#include "../lib/direct_lighting.glsl"
#include "../lib/ibl.glsl"
#include "../lib/tonemap.glsl"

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
#ifdef LNX_STYLE_AMBIENT
	ambient = StyledAmbient(N, V, F0, albedo, metallic, roughness, ao, fragPos);
#endif
	
	// Emission contribution
	
	// Shadow modulation on ambient
#ifndef LNX_STYLE_AMBIENT
	if (u_NumShadowLights > 0 && g_DirectionalShadowFactor < 1.0) {
		float ambientShadow = mix(0.35, 1.0, g_DirectionalShadowFactor);
		ambient *= ambientShadow;
	}
#endif
	
	vec3 color = ambient + directLighting + emission;
#ifdef LNX_STYLE_FINISH
	color = LNX_STYLE_FINISH(StyledSurface(fragPos, N, V, albedo, F0, metallic, roughness, ao), ambient + directLighting) + emission;
#endif
	
	// Sky tinting
#ifndef LNX_STYLE   // (a shader of the user says all of it)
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
#endif
	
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
