// Fragment: water over the lit opaque scene, or (INSIDE) what it does to the view of an eye that is in it, or (REFLECTOR)
// the normals its reflections are traced from (Lighting/TracedReflections)

#include "../lib/frame.glsl"
#define LNX_MIRROR_APART
#include "../lib/shading.glsl"
layout(set = 0, binding = 6) uniform sampler2D uSceneColor;
layout(set = 1, binding = 1) uniform sampler2D tDepth;   // of the opaque scene
layout(set = 1, binding = 2) uniform sampler2D tTraced;      // what its rays found: color * share, share
layout(set = 1, binding = 3) uniform sampler2D tTracedInfo;  // z distance of the water they left from
layout(push_constant) uniform Params { ivec4 P; } PP;        // x 1 = depth holds GL z, y 1 = its reflections are traced, zw size of the image

vec3 waterBehind(vec2 uv, float lod) { return textureLod(uSceneColor, uv, lod).rgb; }
vec4 waterGround(vec2 uv) {
	float d = textureLod(tDepth, uv, 0.0).r;
	vec4 w = F.InvViewProj * vec4(uv * 2.0 - 1.0, PP.P.x != 0 ? d * 2.0 - 1.0 : d, 1.0);
	return vec4(w.xyz / w.w, d < 1.0 ? 1.0 : 0.0);
}
vec2 waterProject(vec3 p) { vec4 c = F.ViewProj * vec4(p, 1.0); return c.xy / max(c.w, 1e-4) * 0.5 + 0.5; }
float waterAway(vec3 p) { return -(F.View * vec4(p, 1.0)).z; }
vec3 waterNear(vec2 uv) { vec4 w = F.InvViewProj * vec4(uv * 2.0 - 1.0, PP.P.x != 0 ? -1.0 : 0.0, 1.0); return w.xyz / w.w; }
vec4 waterTraced(vec2 uv, float away) {
	if (PP.P.y == 0) return vec4(-1.0);
	// The four texels around it that are of this water
	vec2 p = uv * vec2(textureSize(tTraced, 0)) - 0.5, f = fract(p);
	ivec2 base = ivec2(floor(p)), last = textureSize(tTraced, 0) - 1;
	vec4 sum = vec4(0.0);
	float total = 0.0;
	for (int k = 0; k < 4; k++) {
		ivec2 o = ivec2(k & 1, k >> 1), t = clamp(base + o, ivec2(0), last);
		float from = texelFetch(tTracedInfo, t, 0).z;
		if (from <= 0.0) continue;
		float w = ((o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y) + 1e-3) * exp(-abs(from - away) / (0.05 * away + 0.01));
		sum += w * texelFetch(tTraced, t, 0);
		total += w;
	}
	if (total < 1e-5) return vec4(-1.0);
	sum /= total;
	return vec4(sum.rgb / max(sum.a, 1e-4), min(sum.a, 1.0));
}
vec4 waterSun(vec3 p) {
	int i = F.Counts.z;
	if (i < 0) return vec4(0.0);
	vec3 way = normalize(-L[i].DirType.xyz);
	float seen = (F.ShadowParams.x > 0.5 ? SunShadowTap(p) : 1.0) * CloudShadow(i, p);
	return vec4(way, seen);
}
vec3 waterLit(vec3 P, vec3 N, vec3 V, vec3 albedo, float roughness, out vec3 mirror, out vec3 weight) {
	vec3 lit = Shade(P, N, V, albedo, vec3(0.02), 0.0, max(roughness, 0.045), 1.0);
	mirror = gReflection;
	weight = gReflectionWeight;
	return lit + mirror;
}

#define WATER_FRAGMENT
#include "../../../shared/water.glsl"
layout(set = 1, binding = 0, std430) readonly buffer WaterSheetData { WaterLook Look; WaterVertex Vert[]; };
layout(location = 0) out vec4 oColor;

#ifdef INSIDE
void main() {
	vec2 uv = gl_FragCoord.xy / vec2(PP.P.zw);
	oColor = WaterInside(Look, F.CamPos.xyz, waterGround(uv), uv);
}
#else
layout(location = 0) in vec3 vPos;
layout(location = 1) in vec3 vAcross;
layout(location = 2) in vec3 vAlong;
layout(location = 3) in vec4 vAt;
layout(location = 4) in vec3 vFoam;
#ifndef REFLECTOR
layout(location = 1) out int oEntity;
#endif

void main() {
	WaterPoint w;
	w.P = vPos;
	w.V = ViewDir(vPos);
	w.Across = normalize(vAcross);
	w.Along = normalize(vAlong);
	w.At = vAt.xy;
	w.Flow = vAt.zw;
	w.Foam = vFoam.x;
	w.Depth = vFoam.y;
	w.Ends = vFoam.z;
	w.UV = gl_FragCoord.xy / vec2(PP.P.zw);
#ifdef REFLECTOR
	if (gl_FragCoord.z > textureLod(tDepth, w.UV, 0.0).r) discard;   // (another size: not the depth of its own image)
	oColor = WaterReflector(Look, w);
#else
	oColor = ShadeWater(Look, w);
	oEntity = Look.Grid.w;
#endif
}
#endif
