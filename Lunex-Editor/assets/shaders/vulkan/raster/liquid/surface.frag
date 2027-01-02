// Fragment: the liquid over the scene: what is seen through it, what it reflects, its foam
#include "../lib/frame.glsl"
#include "../lib/shading.glsl"
layout(set = 0, binding = 6) uniform sampler2D uSceneColor;
#define LIQUID_DROPS readonly
#include "liquid_draw.glsl"
layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;
layout(location = 1) out int oEntity;

float Away(ivec2 p) { return texelFetch(tDistance, clamp(p, ivec2(0), PP.A.yz - 1), 0).r; }
// How the surface goes along an axis: on the side where it goes on
vec3 Along(ivec2 p, ivec2 e, vec3 here) {
	vec2 size = vec2(PP.A.yz);
	float a = Away(p + e), b = Away(p - e), d = -here.z;
	vec3 next = a > 0.0 ? ViewAt((vec2(p + e) + 0.5) / size, a) - here : vec3(0.0), prev = b > 0.0 ? here - ViewAt((vec2(p - e) + 0.5) / size, b) : vec3(0.0);
	bool goes = a > 0.0, comes = b > 0.0;
	if (goes && comes) return abs(a - d) < abs(b - d) * 0.5 ? next : abs(b - d) < abs(a - d) * 0.5 ? prev : 0.5 * (next + prev);
	if (goes) return next;
	if (comes) return prev;
	return ViewAt((vec2(p + e) + 0.5) / size, d) - here;
}
vec2 Thick(vec2 uv) {
	vec2 t = 1.0 / vec2(textureSize(tThickness, 0)), sum = textureLod(tThickness, uv, 0.0).rg * 2.0;
	for (int i = 0; i < 8; i++) { float a = float(i) * 0.7854; sum += textureLod(tThickness, uv + vec2(cos(a), sin(a)) * t * ((i & 1) == 0 ? 1.5 : 3.0), 0.0).rg * 0.75; }
	return sum / 8.0;
}

void main() {
	ivec2 p = ivec2(gl_FragCoord.xy);
	float away = Away(p);
	if (away <= 0.0) discard;
	vec2 uv = gl_FragCoord.xy / vec2(PP.A.yz);
	vec3 v = ViewAt(uv, away), nv = normalize(cross(Along(p, ivec2(1, 0), v), Along(p, ivec2(0, 1), v)));
	if (nv.z < 0.0) nv = -nv;
	mat3 toWorld = transpose(mat3(F.View));
	vec3 P_ = (inverse(F.View) * vec4(v, 1.0)).xyz, N = normalize(toWorld * nv), V = ViewDir(P_);
	gl_FragDepth = DepthOf(away);

	vec2 amount = Thick(uv);
	float r = D.Liquid[4].w, thick = amount.x, ior = D.Liquid[1].w, rough = D.Liquid[3].w;
	vec3 straight = textureLod(uSceneColor, uv, 0.0).rgb;
	// ---- What is seen through it ----
	vec2 bent = uv - nv.xy * min(thick, 0.6) * (1.0 - 1.0 / ior) * PixelsAt(away) / vec2(PP.A.yz);
	bent = clamp(bent, vec2(0.001), vec2(0.999));
	if (textureLod(tDepth, bent, 0.0).r < gl_FragDepth) bent = uv;   // (something in front of it)
	vec3 behind = textureLod(uSceneColor, bent, rough * 5.0).rgb;
	vec3 through = exp(-D.Liquid[1].rgb * thick);
	float cover = 1.0 - exp(-D.Liquid[2].w * thick);
	// ---- Light ----
	float foam = 1.0 - exp(-amount.y / (r * 0.55)), glow = 1.0 - exp(-thick / (r * 0.7));
	if (D.Liquid[4].x < 0.0) {
		// (the crust breaks in plates: what shines is between them)
		vec3 q = P_ / r * 0.16;
		float plates = abs(Noise(q) - 0.5) + 0.5 * abs(Noise(q * 2.7) - 0.5), crust = smoothstep(0.05, 0.3, plates) * smoothstep(0.15, 0.85, foam);
		glow *= mix(1.0, 0.015, crust) * mix(1.0, 0.35, foam);
		rough = mix(rough, 0.95, crust);
		foam = 0.0;
	}
	vec3 albedo = mix(D.Liquid[2].rgb * cover, vec3(0.86), foam);
	float f0 = (ior - 1.0) / (ior + 1.0);
	f0 *= f0;
	vec3 lit = Shade(P_, N, V, albedo, vec3(f0), 0.0, max(mix(rough, 0.85, foam), 0.045), 1.0);
	// (the sky knows nothing of the ground: what is reflected from below is what the image shows there)
	vec3 R_ = reflect(-V, N);
	vec4 there = F.ViewProj * vec4(P_ + R_ * (6.0 * r + 0.15 * away), 1.0);
	vec2 at = clamp(there.xy / max(there.w, 1e-3) * 0.5 + 0.5, vec2(0.01), vec2(0.99));
	lit += mix(gReflection, textureLod(uSceneColor, at, 2.0 + 4.0 * rough).rgb * gReflectionWeight, smoothstep(0.12, -0.08, R_.y));
	float f = f0 + (1.0 - f0) * pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 5.0);
	vec3 color = lit + behind * through * (1.0 - cover) * (1.0 - foam) * (1.0 - f) + D.Liquid[3].rgb * glow;
	// (its edge is as thin as it is)
	oColor = vec4(mix(straight, color, smoothstep(0.0, r * 0.35, thick)), 1.0);
	oEntity = int(D.Liquid[4].z);
}
