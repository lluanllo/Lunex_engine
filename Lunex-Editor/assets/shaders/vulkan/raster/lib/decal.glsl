// What a decal is painted on, read back from the G-buffer, in place of what mesh.vert gives to a material.
// DecalBegin() fills vPos, vUV, ... for this pixel; WriteDecal() leaves the surface of the material over the one there is.
//
// Two draws for each decal: blending keeps rgb and alpha with one factor, and the alpha of the G-buffer is a value too
// (roughness, metallic, occlusion). The first takes from it its share; the second (P.Skinned = 1) adds the decal's.

struct Decal {
	mat4 World, Inverse;   // the box, from -0.5 to 0.5: projected down its Y axis, the top of the image towards -Z
	vec4 Tint;             // color, opacity
	vec4 Fade;             // cosines: whole up to x, nothing from y; z share of the depth that fades; w channels (1 color, 2 normal, 4 surface)
	ivec4 Ids;             // entity, the only one painted (-1: any), material, 1 = not on what moves
};
layout(set = 3, binding = 0) uniform sampler2D dDepth;
layout(set = 3, binding = 1) uniform isampler2D dEntity;
layout(set = 3, binding = 2) uniform sampler2D dNormalRough;   // (as the meshes left it: a copy)
layout(set = 3, binding = 3, std430) readonly buffer Decals { Decal D[]; };
layout(set = 3, binding = 4, std430) readonly buffer DecalMovers { uint Movers[]; };   // a bit for each entity that moves around

layout(location = 0) flat in int vDecal;
layout(location = 0) out vec4 oEmission;
layout(location = 1) out vec4 oNormalRough;
layout(location = 2) out vec4 oSurface;
layout(location = 3) out vec4 oAlbedo;

vec3 vPos, vNormal, vTangent, vBitangent;
vec2 vUV, vUV1;
vec4 vColor;
vec2 gUvDx, gUvDy;     // of vUV, across a pixel: the ones of the quad jump at the edges of what is behind
float gCover;          // how much of the decal there is here

vec3 DecalPoint(ivec2 px, out float depth) {
	depth = texelFetch(dDepth, px, 0).r;
	vec2 ndc = (vec2(px) + 0.5) * F.Viewport.zw * 2.0 - 1.0 - F.Jitter.xy;
	vec4 world = F.InvViewProj * vec4(ndc, depth * 2.0 - 1.0, 1.0);
	return world.xyz / world.w;
}
// Towards the neighbour that is on the same surface
vec3 DecalStep(ivec2 px, ivec2 way, vec3 here, float depth) {
	ivec2 last = ivec2(F.Viewport.xy) - 1;
	float a, b;
	vec3 next = DecalPoint(min(px + way, last), a), back = DecalPoint(max(px - way, ivec2(0)), b);
	return abs(a - depth) < abs(b - depth) && px + way == min(px + way, last) ? next - here : here - back;
}

void DecalBegin() {
	ivec2 px = ivec2(gl_FragCoord.xy);
	Decal d = D[vDecal];
	float depth;
	vPos = DecalPoint(px, depth);
	vec3 local = (d.Inverse * vec4(vPos, 1.0)).xyz;
	int entity = texelFetch(dEntity, px, 0).r;
	gCover = depth < 1.0 && all(lessThanEqual(abs(local), vec3(0.5))) ? 1.0 : 0.0;
	if (d.Ids.y >= 0 && entity != d.Ids.y) gCover = 0.0;
	if (d.Ids.w == 1 && entity >= 0) {
		uint index = uint(entity) & 0xFFFFFu;
		if ((Movers[index >> 5] & (1u << (index & 31u))) != 0u) gCover = 0.0;
	}
	// (a pixel out of it still runs when one next to it is in: the material may look at the difference)
	if (gCover + abs(dFdx(gCover)) + abs(dFdy(gCover)) == 0.0) discard;

	vec3 dx = DecalStep(px, ivec2(1, 0), vPos, depth), dy = DecalStep(px, ivec2(0, 1), vPos, depth);
	vec3 flat_ = cross(dx, dy);
	flat_ = dot(flat_, flat_) > 0.0 ? normalize(flat_) : normalize(d.World[1].xyz);
	if (dot(flat_, ViewDir(vPos)) < 0.0) flat_ = -flat_;
	gCover *= smoothstep(d.Fade.y, max(d.Fade.x, d.Fade.y + 1e-3), dot(flat_, normalize(d.World[1].xyz)));
	gCover *= clamp((0.5 - abs(local.y)) / max(0.5 * d.Fade.z, 1e-4), 0.0, 1.0);

	vUV = vUV1 = vec2(local.x + 0.5, 0.5 - local.z);
	vec3 ldx = mat3(d.Inverse) * dx, ldy = mat3(d.Inverse) * dy;
	gUvDx = vec2(ldx.x, -ldx.z);
	gUvDy = vec2(ldy.x, -ldy.z);
	vColor = vec4(1.0);
	// The relief of the decal goes over the one of the surface
	vNormal = normalize(texelFetch(dNormalRough, px, 0).xyz);
	vec3 side = d.World[0].xyz, up = -d.World[2].xyz;
	vTangent = normalize(side - vNormal * dot(side, vNormal) + 1e-6);
	vBitangent = cross(vNormal, vTangent);
	if (dot(vBitangent, up) < 0.0) vBitangent = -vBitangent;
}

// (the footprint of what the material does with the UV, when it is not nonsense)
vec2 DecalGradient(vec2 own, vec2 analytic) {
	return dot(own, own) > 64.0 * dot(analytic, analytic) ? analytic : own;
}
vec4 DecalTexture(sampler2D image, vec2 uv) {
	float bias = exp2(F.Jitter.z);
	return textureGrad(image, uv, DecalGradient(dFdx(uv), gUvDx) * bias, DecalGradient(dFdy(uv), gUvDy) * bias);
}

void WriteDecal(GSurface s, float alpha) {
	Decal d = D[vDecal];
	float a = clamp(alpha * d.Tint.a * gCover, 0.0, 1.0);
	if (a < 0.002) discard;
	vec3 F0 = mix(s.F0, s.F0 * d.Tint.rgb, s.Metallic);
	if (P.Skinned == 1) {
		oEmission = vec4(0.0);
		oNormalRough = vec4(0.0, 0.0, 0.0, clamp(s.Roughness, 0.0, 1.0) * a);
		oSurface = vec4(0.0, 0.0, 0.0, clamp(s.AO, 0.0, 1.0) * a);
		oAlbedo = vec4(0.0, 0.0, 0.0, clamp(s.Metallic, 0.0, 1.0) * a);
		return;
	}
	oEmission = vec4(max(s.Emission, vec3(0.0)) * a, a);   // (premultiplied: paint hides the glow under it)
	oNormalRough = vec4(s.N, a);
	oSurface = vec4(clamp(F0, 0.0, 1.0), a);
	oAlbedo = vec4(clamp(s.Albedo * d.Tint.rgb, 0.0, 1.0), a);
}
