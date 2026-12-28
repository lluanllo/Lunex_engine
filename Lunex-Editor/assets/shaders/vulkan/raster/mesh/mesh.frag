// Fragment:
// Classic PBR material (maps + parameters from the material asset) into the G-buffer
// Compiled with: CUT (into a shadow map: only where there is something), DECAL (over what is there), VOXEL (bricks of voxels: foliage from far)

#include "../lib/common.glsl"
#include "../lib/shading.glsl"
#include "../lib/mesh_outputs.glsl"

layout(set = 1, binding = 0) uniform sampler2D tAlbedo;
layout(set = 1, binding = 1) uniform sampler2D tNormal;
layout(set = 1, binding = 2) uniform sampler2D tMetallic;
layout(set = 1, binding = 3) uniform sampler2D tRoughness;
layout(set = 1, binding = 4) uniform sampler2D tAO;
layout(set = 1, binding = 5) uniform sampler2D tEmission;
layout(set = 1, binding = 6) uniform sampler2D tLayered;

#ifdef DECAL
#define MAP(image) DecalTexture(image, uv)
#elif defined(VOXEL)
#define MAP(image) VoxelTexture(image, uv)
#else
#define MAP(image) texture(image, uv, F.Jitter.z)
#endif

void main() {
#ifdef CUT
	Material m = M[P.Entity];   // (Material is the cascade or the tile)
	float there = m.Albedo.a;
	if (m.Maps.x != 0) there *= texture(tAlbedo, vUV * m.UV.xy + m.UV.zw).a;
	if (there < 0.5) discard;
#else
#ifdef DECAL
	DecalBegin();
#endif
#ifdef VOXEL
	VoxelBegin();
#endif
	Material m = M[P.Material];
	vec2 uv = vUV * m.UV.xy + m.UV.zw;
	vec4 albedo = m.Albedo;
	if (m.Maps.x != 0) { vec4 t = MAP(tAlbedo); albedo.rgb *= t.rgb; albedo.a *= t.a; }   // sRGB texture: linear already
#if !defined(DECAL) && !defined(VOXEL)
	if (albedo.a < 0.5) discard;
#endif

	vec3 N = normalize(vNormal);
	if (m.Maps.y != 0) {
		vec3 n = MAP(tNormal).rgb * 2.0 - 1.0;
		n.xy *= m.Params.z;
		N = normalize(mat3(normalize(vTangent), normalize(vBitangent), N) * normalize(n));
	}
#if !defined(DECAL) && !defined(VOXEL)
	if (!gl_FrontFacing) N = -N;
#endif

	float metallic = m.Params.x, roughness = m.Params.y, ao = 1.0;
	vec4 layered = m.Maps2.z != 0 ? MAP(tLayered) : vec4(0.0);
	if (m.Maps2.z != 0 && (m.Maps2.w & 1) != 0) metallic = Channel(layered, (m.Maps2.w >> 4) & 3) * m.Subsurface.w;
	else if (m.Maps.z != 0) metallic = MAP(tMetallic).r * m.Subsurface.w;
	if (m.Maps2.z != 0 && (m.Maps2.w & 2) != 0) roughness = Channel(layered, (m.Maps2.w >> 6) & 3) * m.Emission.w;
	else if (m.Maps.w != 0) roughness = MAP(tRoughness).r * m.Emission.w;
	if (m.Maps2.z != 0 && (m.Maps2.w & 4) != 0) ao = Channel(layered, (m.Maps2.w >> 8) & 3);
	else if (m.Maps2.x != 0) ao = MAP(tAO).r;
	metallic = clamp(metallic, 0.0, 1.0);
	roughness = clamp(roughness, 0.045, 1.0);

	vec3 F0 = mix(vec3(0.08 * m.Params.w), albedo.rgb, metallic);
	vec3 emission = m.Emission.rgb;
	if (m.Maps2.y != 0) emission *= MAP(tEmission).rgb;
	GSurface s = PlainSurface(albedo.rgb, metallic, N, roughness, F0, ao, emission);
	s.Subsurface = vec4(m.Subsurface.rgb, m.Extra.x);
#ifdef DECAL
	WriteDecal(s, albedo.a);
#else
	WriteGBuffer(s);
	oEntity = Inst[vInstance].Ids.x;
#endif
#endif
}
