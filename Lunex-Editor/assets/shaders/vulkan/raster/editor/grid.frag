// Fragment: the floor grid of the editor

#include "../lib/common.glsl"

layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;
void main() {
	vec4 a = F.InvViewProj * vec4(vNDC, -1.0, 1.0);
	vec4 b = F.InvViewProj * vec4(vNDC, 1.0, 1.0);
	vec3 o = a.xyz / a.w, e = b.xyz / b.w;
	vec3 d = e - o;
	if (abs(d.y) < 1e-6) discard;
	float t = -o.y / d.y;
	if (t <= 0.0 || t > 1.0) discard;
	vec3 p = o + d * t;
	vec2 g = p.xz;
	vec2 w = fwidth(g);
	vec2 lines = abs(fract(g - 0.5) - 0.5) / max(w, 1e-5);
	float minor = 1.0 - min(min(lines.x, lines.y), 1.0);
	vec2 g10 = g / 10.0;
	vec2 w10 = fwidth(g10);
	vec2 lines10 = abs(fract(g10 - 0.5) - 0.5) / max(w10, 1e-5);
	float major = 1.0 - min(min(lines10.x, lines10.y), 1.0);
	float alpha = max(minor * 0.25, major * 0.5);
	vec3 col = vec3(0.12);
	if (abs(p.z) < w.y * 1.5) { col = vec3(0.9, 0.25, 0.3); alpha = 0.9; }
	if (abs(p.x) < w.x * 1.5) { col = vec3(0.3, 0.5, 0.95); alpha = 0.9; }
	float fade = clamp(1.0 - length(p - F.CamPos.xyz) / 120.0, 0.0, 1.0);
	alpha *= fade;
	if (alpha < 0.01) discard;
	oColor = vec4(col, alpha);
	vec4 clip = F.ViewProj * vec4(p, 1.0);
	// Slightly behind: geometry lying on y = 0 hides the grid instead of z-fighting with it
	gl_FragDepth = min((clip.z / clip.w) * 0.5 + 0.5 + 2e-6, 1.0);
}
