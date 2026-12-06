// G-buffer of the deferred raster: what the geometry pass writes and the lighting pass reads.
// Attachments, in this order (ViewTargets, ScenePipelines::GBufferPass):
//   0 Emission     RGBA16F  emitted light, anisotropy
//   1 Entity       R32I     entity id (picking, outline)
//   2 NormalRough  RGBA16F  world normal, roughness
//   3 Surface      RGBA8    specular color at normal incidence (F0), ambient occlusion
//   4 Albedo       RGBA8    diffuse color, metallic
//   5 Lobes        RGBA32I  clear coat, sheen, subsurface, anisotropy tangent (8-bit packed)
//   6 Velocity     RG16F    screen uv moved since last frame (motion blur; 0 where nothing was drawn)

struct GSurface {
	vec3 Albedo; float Metallic;
	vec3 N; float Roughness;
	vec3 F0; float AO;
	vec3 Emission;
	float Aniso; vec3 Tangent;
	float Coat, CoatRough; vec3 CoatTint;
	float Sheen, SheenRough; vec3 SheenTint;
	vec4 Subsurface;   // color, amount
};

vec2 OctEncode(vec3 n) {
	n /= abs(n.x) + abs(n.y) + abs(n.z);
	vec2 e = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
	return e;
}
vec3 OctDecode(vec2 e) {
	vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
	if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
	return normalize(n);
}

ivec4 PackLobes(GSurface s) {
	vec2 t = OctEncode(s.Tangent) * 0.5 + 0.5;
	return ivec4(
		int(packUnorm4x8(vec4(clamp(s.CoatTint, 0.0, 1.0), s.Coat))),
		int(packUnorm4x8(vec4(clamp(s.SheenTint, 0.0, 1.0), s.Sheen))),
		int(packUnorm4x8(clamp(s.Subsurface, 0.0, 1.0))),
		int(packUnorm4x8(vec4(clamp(s.CoatRough, 0.0, 1.0), clamp(s.SheenRough, 0.0, 1.0), t))));
}
void UnpackLobes(ivec4 v, inout GSurface s) {
	vec4 coat = unpackUnorm4x8(uint(v.x)), sheen = unpackUnorm4x8(uint(v.y)), rough = unpackUnorm4x8(uint(v.w));
	s.CoatTint = coat.rgb; s.Coat = coat.a;
	s.SheenTint = sheen.rgb; s.Sheen = sheen.a;
	s.Subsurface = unpackUnorm4x8(uint(v.z));
	s.CoatRough = rough.x; s.SheenRough = rough.y;
	s.Tangent = OctDecode(rough.zw * 2.0 - 1.0);
}

// A surface without extra lobes
GSurface PlainSurface(vec3 albedo, float metallic, vec3 N, float roughness, vec3 F0, float ao, vec3 emission) {
	GSurface s;
	s.Albedo = albedo; s.Metallic = metallic; s.N = N; s.Roughness = roughness; s.F0 = F0; s.AO = ao; s.Emission = emission;
	s.Aniso = 0.0; s.Tangent = vec3(1.0, 0.0, 0.0);
	s.Coat = 0.0; s.CoatRough = 0.03; s.CoatTint = vec3(1.0);
	s.Sheen = 0.0; s.SheenRough = 0.5; s.SheenTint = vec3(1.0);
	s.Subsurface = vec4(0.0);
	return s;
}
