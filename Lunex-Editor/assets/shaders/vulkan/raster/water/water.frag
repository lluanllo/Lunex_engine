// Fragment: water over the lit opaque scene, or (INSIDE) what it does to the view of an eye that is in it

#include "../lib/frame.glsl"
#include "../lib/shading.glsl"
layout(set = 0, binding = 6) uniform sampler2D uSceneColor;
layout(set = 1, binding = 1) uniform sampler2D tDepth;   // of the opaque scene
layout(push_constant) uniform Params { ivec4 P; } PP;    // 1 = depth holds GL z

vec3 waterBehind(vec2 uv, float lod) { return textureLod(uSceneColor, uv, lod).rgb; }
vec4 waterGround(vec2 uv) {
	float d = textureLod(tDepth, uv, 0.0).r;
	vec4 w = F.InvViewProj * vec4(uv * 2.0 - 1.0, PP.P.x != 0 ? d * 2.0 - 1.0 : d, 1.0);
	return vec4(w.xyz / w.w, d < 1.0 ? 1.0 : 0.0);
}
vec2 waterProject(vec3 p) { vec4 c = F.ViewProj * vec4(p, 1.0); return c.xy / max(c.w, 1e-4) * 0.5 + 0.5; }
float waterAway(vec3 p) { return -(F.View * vec4(p, 1.0)).z; }
vec3 waterNear(vec2 uv) { vec4 w = F.InvViewProj * vec4(uv * 2.0 - 1.0, PP.P.x != 0 ? -1.0 : 0.0, 1.0); return w.xyz / w.w; }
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
	return lit;
}

#define WATER_FRAGMENT
#include "../../../shared/water.glsl"
layout(set = 1, binding = 0, std430) readonly buffer Water { WaterLook Look; WaterVertex Vert[]; };
layout(location = 0) out vec4 oColor;

#ifdef INSIDE
void main() {
	vec2 uv = gl_FragCoord.xy * F.Viewport.zw;
	oColor = WaterInside(Look, F.CamPos.xyz, waterGround(uv), uv);
}
#else
layout(location = 0) in vec3 vPos;
layout(location = 1) in vec3 vAcross;
layout(location = 2) in vec3 vAlong;
layout(location = 3) in vec4 vAt;
layout(location = 4) in vec3 vFoam;
layout(location = 1) out int oEntity;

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
	w.UV = gl_FragCoord.xy * F.Viewport.zw;
	oColor = ShadeWater(Look, w);
	oEntity = Look.Grid.w;
}
#endif
