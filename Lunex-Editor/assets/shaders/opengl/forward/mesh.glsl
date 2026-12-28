#version 450 core

#ifdef VERTEX

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Normal;
layout(location = 2) in vec2 a_TexCoords;
layout(location = 3) in vec3 a_Tangent;
layout(location = 4) in vec3 a_Bitangent;
layout(location = 5) in int a_EntityID;
layout(location = 6) in ivec4 a_BoneIDs;
layout(location = 7) in vec4  a_BoneWeights;
layout(location = 10) in ivec4 a_BoneIDs2;   // influences 4-7
layout(location = 11) in vec4  a_BoneWeights2;
layout(location = 8) in vec2 a_TexCoords1;   // second UV set
layout(location = 9) in vec4 a_Color;        // vertex color

// Bone palette of the mesh being drawn (only read when u_Skinned != 0)
layout(std430, binding = 4) readonly buffer BoneMatrices {
	mat4 u_Bones[];
};

layout(std140, binding = 0) uniform Camera {
	mat4 u_ViewProjection;
	mat4 u_View;
	mat4 u_Projection;
	vec3 u_ViewPos;
	float _cameraPad;
};

layout(std140, binding = 1) uniform Transform {
	mat4 u_Transform;
	mat4 u_NormalMatrix;   // transpose(inverse(u_Transform)), computed on CPU
	int  u_EntityID;
	int  u_Skinned;        // 1: bones; 2: a plant in the wind, whose record is u_Bones[0]
	int  u_DebugBone;      // >= 0: visualize this bone's weights
};

#include "../../shared/nature_wind.glsl"
#include "../lib/dualquat.glsl"
mat4 GetSkinMatrix() {
	if (u_Skinned != 1) return mat4(1.0);
	if (dot(a_BoneWeights, vec4(1.0)) + dot(a_BoneWeights2, vec4(1.0)) <= 0.0) return mat4(1.0);   // unweighted: rigid
	if (IsDualQuat(u_Bones[a_BoneIDs.x])) {   // Preserve Volume
		DualBlend o = DualStart();
		for (int k = 0; k < 4; k++) DualAdd(o, u_Bones[a_BoneIDs[k]], a_BoneWeights[k]);
		for (int k = 0; k < 4; k++) DualAdd(o, u_Bones[a_BoneIDs2[k]], a_BoneWeights2[k]);
		return DualMatrix(o);
	}
	return a_BoneWeights.x * u_Bones[a_BoneIDs.x] + a_BoneWeights.y * u_Bones[a_BoneIDs.y] +
	       a_BoneWeights.z * u_Bones[a_BoneIDs.z] + a_BoneWeights.w * u_Bones[a_BoneIDs.w] +
	       a_BoneWeights2.x * u_Bones[a_BoneIDs2.x] + a_BoneWeights2.y * u_Bones[a_BoneIDs2.y] +
	       a_BoneWeights2.z * u_Bones[a_BoneIDs2.z] + a_BoneWeights2.w * u_Bones[a_BoneIDs2.w];
}

struct VertexOutput {
	vec3 FragPos;
	vec3 Normal;
	vec2 TexCoords;
	mat3 TBN;
};

layout (location = 0) out VertexOutput Output;
layout (location = 7) out flat int v_EntityID;
layout (location = 9) out float v_DebugWeight;
layout (location = 10) out vec2 v_TexCoords1;
layout (location = 11) out vec4 v_Color;   // < 0 = debug view off
layout (location = 8) out float v_ViewDepth;

void main() {
	mat4 skin = GetSkinMatrix();
	vec4 worldPos = u_Transform * (skin * vec4(a_Position, 1.0));
	mat3 normalMatrix = mat3(u_NormalMatrix);
	vec3 N = normalize(normalMatrix * (mat3(skin) * a_Normal));
	if (u_Skinned == 2) worldPos.xyz += PlantWind(u_Bones[0][0], worldPos.xyz, u_Transform[3].xyz, length(u_Transform[1].xyz), a_Color);
	Output.FragPos = worldPos.xyz;
	Output.Normal = N;
	Output.TexCoords = a_TexCoords;
	v_TexCoords1 = a_TexCoords1;
	v_Color = a_Color;
	
	vec3 T = normalize(normalMatrix * (mat3(skin) * a_Tangent));
	T = normalize(T - dot(T, N) * N); // Re-orthogonalize
	vec3 B = cross(N, T) * sign(dot(cross(a_Normal, a_Tangent), a_Bitangent)); // Preserve handedness
	Output.TBN = mat3(T, B, N);
	
	v_EntityID = u_EntityID;

	v_DebugWeight = -1.0;
	if (u_DebugBone >= 0) {
		v_DebugWeight = 0.0;
		for (int k = 0; k < 4; k++) {
			if (a_BoneIDs[k] == u_DebugBone) v_DebugWeight += a_BoneWeights[k];
			if (a_BoneIDs2[k] == u_DebugBone) v_DebugWeight += a_BoneWeights2[k];
		}
	}
	
	vec4 clipPos = u_ViewProjection * worldPos;
	v_ViewDepth = -(u_View * worldPos).z; // linear view depth for CSM cascades (clip.w is 1 in orthographic views)
	gl_Position = clipPos;
}

#elif defined(FRAGMENT)

layout(location = 0) out vec4 FragColor;
layout(location = 1) out int o_EntityID;

struct VertexOutput {
	vec3 FragPos;
	vec3 Normal;
	vec2 TexCoords;
	mat3 TBN;
};

layout (location = 0) in VertexOutput Input;
layout (location = 7) in flat int v_EntityID;
layout (location = 9) in float v_DebugWeight;
layout (location = 10) in vec2 v_TexCoords1;
layout (location = 11) in vec4 v_Color;

vec3 WeightHeatmap(float w) {
	w = clamp(w, 0.0, 1.0);
	return w < 0.5 ? mix(vec3(0.05, 0.1, 0.9), vec3(0.1, 0.9, 0.2), w * 2.0)
	               : mix(vec3(0.1, 0.9, 0.2), vec3(1.0, 0.1, 0.05), (w - 0.5) * 2.0);
}
layout (location = 8) in float v_ViewDepth;

layout(std140, binding = 0) uniform Camera { mat4 u_ViewProjection; mat4 u_View; mat4 u_Projection; vec3 u_ViewPos; float _cameraPad; } lnx_cam;

// Direction from a surface point to the viewer (orthographic cameras: the same for every point)
vec3 ViewDirection(vec3 p, vec3 viewPos) {
	return lnx_cam.u_Projection[3][3] > 0.5 ? normalize(vec3(lnx_cam.u_View[0][2], lnx_cam.u_View[1][2], lnx_cam.u_View[2][2])) : normalize(viewPos - p);
}

// ============ MATERIAL PROPERTIES ============
layout(std140, binding = 2) uniform Material {
	vec4 u_Color;
	float u_Metallic;
	float u_Roughness;
	float u_Specular;
	float u_EmissionIntensity;
	vec3 u_EmissionColor;
	float u_NormalIntensity;
	vec3 u_ViewPos;
	
	int u_UseAlbedoMap;
	int u_UseNormalMap;
	int u_UseMetallicMap;
	int u_UseRoughnessMap;
	int u_UseSpecularMap;
	int u_UseEmissionMap;
	int u_UseAOMap;
	float _padding2;
	
	float u_MetallicMultiplier;
	float u_RoughnessMultiplier;
	float u_SpecularMultiplier;
	float u_AOMultiplier;

	// Detail normals & layered texture
	int u_DetailNormalCount;
	int u_UseLayeredTexture;
	int u_LayeredMetallicChannel;   // 0=R, 1=G, 2=B, 3=A
	int u_LayeredRoughnessChannel;

	int u_LayeredAOChannel;
	int u_LayeredUseMetallic;
	int u_LayeredUseRoughness;
	int u_LayeredUseAO;

	// Explicit padding to align vec4 to 16-byte boundary (std140)
	float _detailPad0;

	vec4 u_DetailNormalIntensities;
	vec4 u_DetailNormalTilingX;
	vec4 u_DetailNormalTilingY;

	vec4 u_SubsurfaceColorAmount;   // rgb = scatter color, a = amount
	vec4 u_UVTilingOffset;          // xy = tiling, zw = offset
};

// Material UV transform (tiling 0 = legacy upload without the field -> identity)
vec2 MaterialUV() {
	vec2 tiling = (u_UVTilingOffset.x == 0.0 && u_UVTilingOffset.y == 0.0) ? vec2(1.0) : u_UVTilingOffset.xy;
	return Input.TexCoords * tiling + u_UVTilingOffset.zw;
}


// Subsurface of the current fragment (material UBO or node graph)
vec4 g_Subsurface = vec4(0.0);

// ============ TEXTURE SAMPLERS ============
#ifndef LNX_MATERIAL_GRAPH
layout (binding = 0) uniform sampler2D u_AlbedoMap;
layout (binding = 1) uniform sampler2D u_NormalMap;
layout (binding = 2) uniform sampler2D u_MetallicMap;
layout (binding = 3) uniform sampler2D u_RoughnessMap;
layout (binding = 4) uniform sampler2D u_SpecularMap;
layout (binding = 5) uniform sampler2D u_EmissionMap;
layout (binding = 6) uniform sampler2D u_AOMap;
layout (binding = 7) uniform sampler2D u_LayeredMap;
#endif

// ============ DETAIL NORMAL MAP SAMPLERS ============
#ifndef LNX_MATERIAL_GRAPH
layout (binding = 12) uniform sampler2D u_DetailNormal0;
layout (binding = 13) uniform sampler2D u_DetailNormal1;
layout (binding = 14) uniform sampler2D u_DetailNormal2;
layout (binding = 15) uniform sampler2D u_DetailNormal3;
#endif

// ============ LIGHTING LIBRARY ============
#include "../lib/direct_lighting.glsl"
#include "../lib/ibl.glsl"
#include "../lib/tonemap.glsl"

const float MIN_ROUGHNESS = 0.045;

// ============ HELPER: SAMPLE CHANNEL FROM LAYERED TEXTURE ============

float SampleLayeredChannel(vec4 layeredSample, int channel) {
	if (channel == 0) return layeredSample.r;
	if (channel == 1) return layeredSample.g;
	if (channel == 2) return layeredSample.b;
	return layeredSample.a;
}

// ============ HELPER: BLEND DETAIL NORMALS (UDN blending) ============

vec3 BlendNormals_UDN(vec3 base, vec3 detail) {
	return normalize(vec3(base.xy + detail.xy, base.z));
}

vec3 SampleDetailNormal(sampler2D detailMap, vec2 uv, float tilingX, float tilingY) {
	vec2 detailUV = uv * vec2(tilingX, tilingY);
	vec3 n = texture(detailMap, detailUV).rgb;
	return n * 2.0 - 1.0;
}

#ifdef LNX_MATERIAL_GRAPH
// ============ NODE GRAPH MATERIAL (code generated by MaterialGraphCompiler) ============
#define LNX_UV Input.TexCoords
#define LNX_UV1 v_TexCoords1
#define LNX_COLOR v_Color
#define LNX_POS Input.FragPos
// Two-sided: back faces (glass seen from inside, planes seen from behind) face the viewer
#define LNX_NORMAL ((gl_FrontFacing ? 1.0 : -1.0) * normalize(Input.Normal))
#define LNX_TBN Input.TBN
#define LNX_VIEWPOS u_ViewPos

layout(std140, binding = 11) uniform GraphParams {
	vec4 u_GraphParams[512];   // [0].x = time
};
layout (binding = 0) uniform sampler2D u_GraphTex0;
layout (binding = 1) uniform sampler2D u_GraphTex1;
layout (binding = 2) uniform sampler2D u_GraphTex2;
layout (binding = 3) uniform sampler2D u_GraphTex3;
layout (binding = 4) uniform sampler2D u_GraphTex4;
layout (binding = 5) uniform sampler2D u_GraphTex5;
layout (binding = 6) uniform sampler2D u_GraphTex6;
layout (binding = 7) uniform sampler2D u_GraphTex7;
layout (binding = 12) uniform sampler2D u_GraphTex8;
layout (binding = 13) uniform sampler2D u_GraphTex9;
layout (binding = 14) uniform sampler2D u_GraphTex10;
layout (binding = 15) uniform sampler2D u_GraphTex11;

// Engine data for the node graph (same blocks as the vertex stage; instanced to avoid name clashes)
layout(std140, binding = 1) uniform Transform { mat4 u_Transform; mat4 u_NormalMatrix; int u_EntityID; int u_Skinned; int u_DebugBone; } lnx_xf;
#define LNX_VIEW lnx_cam.u_View
#define LNX_VIEWPROJ lnx_cam.u_ViewProjection
#define LNX_MODEL lnx_xf.u_Transform
#define LNX_MODEL_INV transpose(lnx_xf.u_NormalMatrix)
#define LNX_OBJECT_ID float(lnx_xf.u_EntityID)
#define LNX_OBJPOS (LNX_MODEL_INV * vec4(LNX_POS, 1.0)).xyz
#ifdef LNX_FORWARD_HDR
layout (binding = 16) uniform sampler2D u_SceneColor;   // opaque scene (mipmapped) for refraction
#endif

// Shader to RGB: full lighting of a closure (forward pass)
vec3 lnx_light(vec3 albedo, float metallic, float roughness, float specular, vec3 N, float ao) {
	vec3 V = ViewDirection(Input.FragPos, u_ViewPos);
	roughness = max(roughness, MIN_ROUGHNESS);
	vec3 F0 = mix(vec3(MIN_DIELECTRIC_F0 * specular * 2.0), albedo, metallic);
	vec3 c = CalculateDirectLighting(N, V, F0, albedo, metallic, roughness, Input.FragPos, ao, v_ViewDepth, g_Subsurface.rgb, g_Subsurface.a);
	c += (u_UseIBL != 0) ? CalculateIBLAmbient(N, V, F0, albedo, metallic, roughness, ao) : CalculateFallbackAmbient(N, V, F0, albedo, metallic, roughness, ao);
	return c;
}

// @LNX_GRAPH_CODE@
#endif

void main() {
#ifdef LNX_MATERIAL_GRAPH
	LnxBSDF gm = lnx_evaluate_graph();
#ifndef LNX_FORWARD_HDR
	if (gm.Alpha < 0.5) discard;   // previews: alpha clip
#endif
	float metallic = clamp(gm.Metallic, 0.0, 1.0);
	float transmission = clamp(gm.Transmission, 0.0, 1.0) * (1.0 - metallic);
	vec3 baseColor = max(gm.BaseColor, vec3(0.0));     // node colors are linear (image nodes decode sRGB)
	vec3 albedo = baseColor * (1.0 - transmission);    // transmitted light replaces the diffuse part
	float alpha = clamp(gm.Alpha, 0.0, 1.0);
	vec3 N = normalize(gm.Normal);
	float roughness = max(clamp(gm.Roughness, 0.0, 1.0), MIN_ROUGHNESS);
	float specular = max(gm.Specular, 0.0);
	float ao = clamp(gm.AO, 0.0, 1.0);
	g_Subsurface = gm.Subsurface;
	g_CoatWeight = clamp(gm.Coat, 0.0, 1.0); g_CoatRoughness = gm.CoatRoughness; g_CoatTint = gm.CoatTint;
	g_SheenWeight = clamp(gm.Sheen, 0.0, 1.0); g_SheenRoughness = gm.SheenRoughness; g_SheenTint = gm.SheenTint;
	g_SpecularTint = gm.SpecularTint;
	g_Aniso = clamp(gm.Anisotropy, 0.0, 1.0);
	g_AnisoTangent = lnx_aniso_tangent(gm.Tangent, N, 0.0);
#else
	// ========== TEXTURE SAMPLING ==========
	
	vec3 albedo;
	float alpha = u_Color.a;
	if (u_UseAlbedoMap != 0) {
		vec4 texColor = texture(u_AlbedoMap, MaterialUV());
		albedo = texColor.rgb;   // sRGB texture: already linear
		alpha *= texColor.a;
	} else {
		albedo = pow(u_Color.rgb, vec3(2.2));
	}
	
	// ========== NORMAL MAPPING ==========
	vec3 N;
	if (u_UseNormalMap != 0) {
		vec3 normalMap = texture(u_NormalMap, MaterialUV()).rgb;
		normalMap = normalMap * 2.0 - 1.0;
		normalMap.xy *= u_NormalIntensity;
		normalMap = normalize(normalMap);
		
		// Blend detail normals (UDN method)
		if (u_DetailNormalCount > 0) {
			vec3 detailN;
			detailN = SampleDetailNormal(u_DetailNormal0, MaterialUV(), u_DetailNormalTilingX.x, u_DetailNormalTilingY.x);
			detailN.xy *= u_DetailNormalIntensities.x;
			normalMap = BlendNormals_UDN(normalMap, detailN);
		}
		if (u_DetailNormalCount > 1) {
			vec3 detailN;
			detailN = SampleDetailNormal(u_DetailNormal1, MaterialUV(), u_DetailNormalTilingX.y, u_DetailNormalTilingY.y);
			detailN.xy *= u_DetailNormalIntensities.y;
			normalMap = BlendNormals_UDN(normalMap, detailN);
		}
		if (u_DetailNormalCount > 2) {
			vec3 detailN;
			detailN = SampleDetailNormal(u_DetailNormal2, MaterialUV(), u_DetailNormalTilingX.z, u_DetailNormalTilingY.z);
			detailN.xy *= u_DetailNormalIntensities.z;
			normalMap = BlendNormals_UDN(normalMap, detailN);
		}
		if (u_DetailNormalCount > 3) {
			vec3 detailN;
			detailN = SampleDetailNormal(u_DetailNormal3, MaterialUV(), u_DetailNormalTilingX.w, u_DetailNormalTilingY.w);
			detailN.xy *= u_DetailNormalIntensities.w;
			normalMap = BlendNormals_UDN(normalMap, detailN);
		}
		
		N = normalize(Input.TBN * normalMap);
	} else {
		N = normalize(Input.Normal);
		
		// Even without a base normal map, detail normals can be used
		if (u_DetailNormalCount > 0) {
			vec3 detailAccum = vec3(0.0, 0.0, 1.0);
			if (u_DetailNormalCount > 0) {
				vec3 d = SampleDetailNormal(u_DetailNormal0, MaterialUV(), u_DetailNormalTilingX.x, u_DetailNormalTilingY.x);
				d.xy *= u_DetailNormalIntensities.x;
				detailAccum = BlendNormals_UDN(detailAccum, d);
			}
			if (u_DetailNormalCount > 1) {
				vec3 d = SampleDetailNormal(u_DetailNormal1, MaterialUV(), u_DetailNormalTilingX.y, u_DetailNormalTilingY.y);
				d.xy *= u_DetailNormalIntensities.y;
				detailAccum = BlendNormals_UDN(detailAccum, d);
			}
			if (u_DetailNormalCount > 2) {
				vec3 d = SampleDetailNormal(u_DetailNormal2, MaterialUV(), u_DetailNormalTilingX.z, u_DetailNormalTilingY.z);
				d.xy *= u_DetailNormalIntensities.z;
				detailAccum = BlendNormals_UDN(detailAccum, d);
			}
			if (u_DetailNormalCount > 3) {
				vec3 d = SampleDetailNormal(u_DetailNormal3, MaterialUV(), u_DetailNormalTilingX.w, u_DetailNormalTilingY.w);
				d.xy *= u_DetailNormalIntensities.w;
				detailAccum = BlendNormals_UDN(detailAccum, d);
			}
			N = normalize(Input.TBN * detailAccum);
		}
	}
	
	// ========== LAYERED TEXTURE SAMPLING ==========
	vec4 layeredSample = vec4(0.0);
	if (u_UseLayeredTexture != 0) {
		layeredSample = texture(u_LayeredMap, MaterialUV());
	}
	
	// ========== METALLIC ==========
	float metallic = u_Metallic;
	if (u_UseLayeredTexture != 0 && u_LayeredUseMetallic != 0) {
		metallic = clamp(SampleLayeredChannel(layeredSample, u_LayeredMetallicChannel) * u_MetallicMultiplier, 0.0, 1.0);
	} else if (u_UseMetallicMap != 0) {
		metallic = clamp(texture(u_MetallicMap, MaterialUV()).r * u_MetallicMultiplier, 0.0, 1.0);
	}
	
	// ========== ROUGHNESS ==========
	float roughness = u_Roughness;
	if (u_UseLayeredTexture != 0 && u_LayeredUseRoughness != 0) {
		roughness = clamp(SampleLayeredChannel(layeredSample, u_LayeredRoughnessChannel) * u_RoughnessMultiplier, 0.0, 1.0);
	} else if (u_UseRoughnessMap != 0) {
		roughness = clamp(texture(u_RoughnessMap, MaterialUV()).r * u_RoughnessMultiplier, 0.0, 1.0);
	}
	roughness = max(roughness, MIN_ROUGHNESS);
	
	float specular = u_Specular;
	if (u_UseSpecularMap != 0) {
		specular = clamp(texture(u_SpecularMap, MaterialUV()).r * u_SpecularMultiplier, 0.0, 1.0);
	}
	
	// ========== AMBIENT OCCLUSION ==========
	float ao = 1.0;
	if (u_UseLayeredTexture != 0 && u_LayeredUseAO != 0) {
		ao = clamp(SampleLayeredChannel(layeredSample, u_LayeredAOChannel) * u_AOMultiplier, 0.0, 1.0);
	} else if (u_UseAOMap != 0) {
		ao = clamp(texture(u_AOMap, MaterialUV()).r * u_AOMultiplier, 0.0, 1.0);
	}
	
	g_Subsurface = u_SubsurfaceColorAmount;
#endif // LNX_MATERIAL_GRAPH

	// ========== PBR LIGHTING ==========
	
	vec3 V = ViewDirection(Input.FragPos, u_ViewPos);
	
	vec3 F0 = vec3(MIN_DIELECTRIC_F0 * specular * 2.0);
	F0 = mix(F0, albedo, metallic);
#ifdef LNX_MATERIAL_GRAPH
	F0 = mix(vec3(MIN_DIELECTRIC_F0 * specular * 2.0) * g_SpecularTint, baseColor, metallic);
#endif
	
	vec3 directLighting = CalculateDirectLighting(N, V, F0, albedo, metallic, roughness, Input.FragPos, ao, v_ViewDepth, g_Subsurface.rgb, g_Subsurface.a);
	
	vec3 ambient;
	if (u_UseIBL != 0) {
		ambient = CalculateIBLAmbient(N, V, F0, albedo, metallic, roughness, ao);
	} else {
		ambient = CalculateFallbackAmbient(N, V, F0, albedo, metallic, roughness, ao);
	}
	ambient = LayerAmbient(ambient, N, V, ao);
#ifdef LNX_STYLE_AMBIENT
	ambient = StyledAmbient(N, V, F0, albedo, metallic, roughness, ao, Input.FragPos);
#endif
	
	// ========== EMISSION ==========
	
	vec3 emission = vec3(0.0);
	float emissiveLuminance = 0.0;
	
#ifdef LNX_MATERIAL_GRAPH
	emission = max(gm.Emission, vec3(0.0));
	emissiveLuminance = dot(emission, vec3(0.2126, 0.7152, 0.0722));
#else
	if (u_EmissionIntensity > EPSILON) {
		emission = u_EmissionColor * u_EmissionIntensity;
		if (u_UseEmissionMap != 0) {
			vec3 emissionTex = texture(u_EmissionMap, MaterialUV()).rgb;
			emission = emissionTex * u_EmissionColor * u_EmissionIntensity;
		}
		
		emissiveLuminance = dot(emission, vec3(0.2126, 0.7152, 0.0722));
	}
	
#endif
	// ========== EMISSIVE CONTRIBUTION ==========
	
	
	// ========== FINAL COMPOSITION ==========
	
#ifndef LNX_STYLE_AMBIENT
	if (u_NumShadowLights > 0 && g_DirectionalShadowFactor < 1.0) {
		float ambientShadow = mix(0.35, 1.0, g_DirectionalShadowFactor);
		ambient *= ambientShadow;
	}
#endif
	
	vec3 color = ambient + directLighting + emission;
#ifdef LNX_STYLE_FINISH
	color = LNX_STYLE_FINISH(StyledSurface(Input.FragPos, N, V, albedo, F0, metallic, roughness, ao), ambient + directLighting) + emission;
#endif
	
	// Sky color tinting on shadowed areas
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
		
		vec3 skyTint = skyColor * u_SkyTintStrength * shadowAmount * albedo;
		color += skyTint;
	}
#endif
	
	// ========== TRANSMISSION (glass / refraction / transparent BSDF) ==========
#ifdef LNX_MATERIAL_GRAPH
	if (transmission > 0.0) {
		vec3 dir = gm.Refract > 0.5 ? refract(-V, N, 1.0 / max(gm.IOR, 1.0001)) : -V;
		if (dot(dir, dir) < 1e-6) dir = reflect(-V, N);   // total internal reflection
		vec3 Fv = F_Schlick(max(dot(N, V), 0.0), F0);
#ifdef LNX_FORWARD_HDR
		// Screen-space refraction: the opaque scene seen through the surface, blurred by roughness
		vec4 clip = lnx_cam.u_ViewProjection * vec4(Input.FragPos + dir * 0.35, 1.0);
		vec2 uv = clamp(clip.xy / max(clip.w, 1e-4) * 0.5 + 0.5, vec2(0.001), vec2(0.999));
		vec3 behind = textureLod(u_SceneColor, uv, roughness * 6.0).rgb;
#else
		// Previews: refract the environment
		vec3 behind = (u_UseIBL != 0) ? textureLod(u_PrefilteredMap, dir, roughness * MAX_REFLECTION_LOD).rgb * u_IBLIntensity : vec3(0.5);
#endif
		color += behind * baseColor * transmission * (1.0 - Fv);
	}
#endif

#ifdef LNX_FORWARD_HDR
	// Transparent / forward pass: linear HDR, premultiplied alpha (blend ONE, ONE_MINUS_SRC_ALPHA)
	if (v_DebugWeight >= 0.0) { FragColor = vec4(WeightHeatmap(v_DebugWeight), 1.0); o_EntityID = v_EntityID; return; }
	FragColor = vec4(color * alpha, alpha);
	o_EntityID = v_EntityID;
#else
	// Tone mapping
	color = ACESFilm(color);

	// Gamma correction
	color = pow(color, vec3(1.0 / 2.2));

	if (v_DebugWeight >= 0.0) { FragColor = vec4(WeightHeatmap(v_DebugWeight), 1.0); o_EntityID = v_EntityID; return; }
	FragColor = vec4(color, alpha);
	o_EntityID = v_EntityID;
#endif
}

#endif