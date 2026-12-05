// Fragment:
// Classic PBR material (maps + parameters from the material asset)

#include "../lib/common.glsl"
#include "../lib/shading.glsl"

layout(set = 1, binding = 0) uniform sampler2D tAlbedo;
layout(set = 1, binding = 1) uniform sampler2D tNormal;
layout(set = 1, binding = 2) uniform sampler2D tMetallic;
layout(set = 1, binding = 3) uniform sampler2D tRoughness;
layout(set = 1, binding = 4) uniform sampler2D tAO;
layout(set = 1, binding = 5) uniform sampler2D tEmission;
layout(set = 1, binding = 6) uniform sampler2D tLayered;

void main() {
	Material m = M[P.Material];
	vec2 uv = vUV * m.UV.xy + m.UV.zw;
	vec4 albedo = m.Albedo;
	if (m.Maps.x != 0) { vec4 t = texture(tAlbedo, uv); albedo.rgb *= pow(max(t.rgb, vec3(0.0)), vec3(2.2)); albedo.a *= t.a; }
	if (albedo.a < 0.5) discard;

	vec3 N = normalize(vNormal);
	if (m.Maps.y != 0) {
		vec3 n = texture(tNormal, uv).rgb * 2.0 - 1.0;
		n.xy *= m.Params.z;
		N = normalize(mat3(normalize(vTangent), normalize(vBitangent), N) * normalize(n));
	}
	if (!gl_FrontFacing) N = -N;

	float metallic = m.Params.x, roughness = m.Params.y, ao = 1.0;
	vec4 layered = m.Maps2.z != 0 ? texture(tLayered, uv) : vec4(0.0);
	if (m.Maps2.z != 0 && (m.Maps2.w & 1) != 0) metallic = Channel(layered, (m.Maps2.w >> 4) & 3) * m.Subsurface.w;
	else if (m.Maps.z != 0) metallic = texture(tMetallic, uv).r * m.Subsurface.w;
	if (m.Maps2.z != 0 && (m.Maps2.w & 2) != 0) roughness = Channel(layered, (m.Maps2.w >> 6) & 3) * m.Emission.w;
	else if (m.Maps.w != 0) roughness = texture(tRoughness, uv).r * m.Emission.w;
	if (m.Maps2.z != 0 && (m.Maps2.w & 4) != 0) ao = Channel(layered, (m.Maps2.w >> 8) & 3);
	else if (m.Maps2.x != 0) ao = texture(tAO, uv).r;
	metallic = clamp(metallic, 0.0, 1.0);
	roughness = clamp(roughness, 0.045, 1.0);
	gSubsurface = vec4(m.Subsurface.rgb, m.Extra.x);

	vec3 V = ViewDir(vPos);
	vec3 F0 = mix(vec3(0.08 * m.Params.w), albedo.rgb, metallic);
	vec3 color = Shade(vPos, N, V, albedo.rgb, F0, metallic, roughness, ao);
	vec3 emission = m.Emission.rgb;
	if (m.Maps2.y != 0) emission *= pow(texture(tEmission, uv).rgb, vec3(2.2));
	oColor = vec4(color + emission, LightFraction(emission, color + emission));
	oEntity = P.Entity;
	WriteSurface(N, V, F0, roughness, albedo.rgb, metallic);
}
