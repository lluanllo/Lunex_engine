// Material: classic PBR (maps + parameters), the hit group every scene has
// Classic PBR materials (maps + parameters). LnxBSDF of the graph library
// Compiled with: PT_TRACE, STAGE_CHIT | STAGE_AHIT | STAGE_SHADOW | STAGE_CALL

#include "../lib/common.glsl"
#include "header.glsl"

struct LnxBSDF {
	vec3 BaseColor; float Metallic; float Roughness; float Specular;
	vec3 Emission; vec3 Normal; float AO; float Alpha; vec4 Subsurface;
	float IOR; float Transmission; float Refract; vec3 SpecularTint;
	float Coat; float CoatRoughness; float CoatIOR; vec3 CoatTint;
	float Sheen; float SheenRoughness; vec3 SheenTint;
	float Anisotropy; vec3 Tangent;
	float Translucent; vec3 SubsurfaceRadius; vec3 SubsurfaceAlbedo;
	vec3 VolAbsorption; vec3 VolScatter; vec3 VolEmission; float VolG;
};
vec4 classicTex(int i, vec2 uv) {
	vec2 size = vec2(textureSize(uTextures[nonuniformEXT(gI.Tex[i])], 0));
	return textureLod(uTextures[nonuniformEXT(gI.Tex[i])], uv, max(gLod + 0.5 * log2(size.x * size.y), 0.0));
}
float channelOf(vec4 s, int c) { return c == 0 ? s.r : c == 1 ? s.g : c == 2 ? s.b : s.a; }
LnxBSDF lnx_evaluate_graph() {
	Material m = M[gI.Material];
	vec2 uv = gUV * m.UV.xy + m.UV.zw;
	gLod += 0.5 * log2(max(abs(m.UV.x * m.UV.y), 1e-6));
	LnxBSDF b;
	vec4 albedo = m.Albedo;
	if (m.Maps.x != 0) { vec4 t = classicTex(0, uv); albedo.rgb *= pow(max(t.rgb, vec3(0.0)), vec3(2.2)); albedo.a *= t.a; }
	vec3 N = gNormal;
	if (m.Maps.y != 0) {
		vec3 n = classicTex(1, uv).rgb * 2.0 - 1.0;
		n.xy *= m.Params.z;
		N = normalize(mat3(gTBN[0], gTBN[1], gFront ? gNormal : -gNormal) * normalize(n));
		if (!gFront) N = -N;
	}
	float metallic = m.Params.x, roughness = m.Params.y, ao = 1.0;
	vec4 layered = m.Maps2.z != 0 ? classicTex(6, uv) : vec4(0.0);
	if (m.Maps2.z != 0 && (m.Maps2.w & 1) != 0) metallic = channelOf(layered, (m.Maps2.w >> 4) & 3) * m.Subsurface.w;
	else if (m.Maps.z != 0) metallic = classicTex(2, uv).r * m.Subsurface.w;
	if (m.Maps2.z != 0 && (m.Maps2.w & 2) != 0) roughness = channelOf(layered, (m.Maps2.w >> 6) & 3) * m.Emission.w;
	else if (m.Maps.w != 0) roughness = classicTex(3, uv).r * m.Emission.w;
	if (m.Maps2.z != 0 && (m.Maps2.w & 4) != 0) ao = channelOf(layered, (m.Maps2.w >> 8) & 3);
	else if (m.Maps2.x != 0) ao = classicTex(4, uv).r;
	vec3 emission = m.Emission.rgb;
	if (m.Maps2.y != 0) emission *= pow(max(classicTex(5, uv).rgb, vec3(0.0)), vec3(2.2));
	b.BaseColor = albedo.rgb; b.Alpha = albedo.a; b.Metallic = clamp(metallic, 0.0, 1.0); b.Roughness = clamp(roughness, 0.0, 1.0);
	b.Specular = m.Params.w; b.Emission = emission; b.Normal = N; b.AO = ao; b.Subsurface = vec4(m.Subsurface.rgb, m.Extra.x);
	b.IOR = 1.5; b.Transmission = 0.0; b.Refract = 1.0; b.SpecularTint = vec3(1.0);
	b.Coat = 0.0; b.CoatRoughness = 0.03; b.CoatIOR = 1.5; b.CoatTint = vec3(1.0);
	b.Sheen = 0.0; b.SheenRoughness = 0.5; b.SheenTint = vec3(1.0);
	b.Anisotropy = 0.0; b.Tangent = vec3(1.0, 0.0, 0.0);
	b.Translucent = 0.0; b.SubsurfaceRadius = max(m.Subsurface.rgb, vec3(0.02)) * 0.05; b.SubsurfaceAlbedo = albedo.rgb;
	b.VolAbsorption = vec3(0.0); b.VolScatter = vec3(0.0); b.VolEmission = vec3(0.0); b.VolG = 0.0;
	return b;
}

#include "hit_main.glsl"
