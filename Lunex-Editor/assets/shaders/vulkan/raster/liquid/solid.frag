// Fragment: the obstacles of the graph, as they are (or as glass): a ray that walks to their surface
#include "../lib/frame.glsl"
#include "../lib/shading.glsl"
#define LIQUID_DROPS readonly
#include "liquid_draw.glsl"
#include "../gas/gas_shapes.glsl"
layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;
layout(location = 1) out int oEntity;
float Here(vec3 g) { vec3 none; return ShapesAt(int(D.Solids[0].Middle.x), int(D.Solids[0].Middle.y), g, none); }
void main() {
	vec2 uv = gl_FragCoord.xy / vec2(PP.A.yz);
	mat4 back = inverse(F.View);
	bool parallel_ = F.Proj[3][3] != 0.0;
	vec3 v = ViewAt(uv, 1.0), from = (back * vec4(parallel_ ? vec3(v.xy, 0.0) : vec3(0.0), 1.0)).xyz, way = mat3(back) * (parallel_ ? vec3(0.0, 0.0, -1.0) : normalize(v));
	vec3 o = (D.ToGrid * vec4(from, 1.0)).xyz, r = mat3(D.ToGrid) * way;   // cells for each meter
	vec3 inv = 1.0 / (mix(vec3(-1.0), vec3(1.0), greaterThanEqual(r, vec3(0.0))) * max(abs(r), vec3(1e-6)));
	vec3 a = -o * inv, b = (vec3(D.Size.xyz) - o) * inv, lo = min(a, b), hi = max(a, b);
	float t = max(max(lo.x, max(lo.y, lo.z)), 0.02), end = min(hi.x, min(hi.y, hi.z));
	if (t >= end) discard;
	float cell = D.Step.y, d = Here(o + r * t);
	bool cut = d < 0.0;   // (the side of the box goes through it: flat there)
	for (int i = 0; i < 110 && !cut; i++) {
		if (d < cell * 0.03) break;
		t += max(d * 0.7, cell * 0.02);
		if (t >= end) discard;
		d = Here(o + r * t);
	}
	if (d > cell * 0.2) discard;
	vec3 g = o + r * t, P_ = from + way * t, n;
	const float e = 0.35;
	n = vec3(Here(g + vec3(e, 0, 0)) - Here(g - vec3(e, 0, 0)), Here(g + vec3(0, e, 0)) - Here(g - vec3(0, e, 0)), Here(g + vec3(0, 0, e)) - Here(g - vec3(0, 0, e)));
	if (cut) n = -r;
	vec3 N = normalize(mat3(D.ToWorld) * n), V = -way;
	float away = -(F.View * vec4(P_, 1.0)).z;
	gl_FragDepth = DepthOf(away);
	vec4 look = D.Liquid[5];
	vec3 lit = Shade(P_, N, V, look.rgb * look.a, vec3(0.04), 0.0, look.a < 0.99 ? 0.05 : 0.8, 1.0) + gReflection;
	float f = 0.04 + 0.96 * pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 5.0);
	oColor = vec4(lit, look.a < 0.99 ? clamp(look.a + f, 0.0, 1.0) : 1.0);
	oEntity = int(D.Liquid[4].z);
}
