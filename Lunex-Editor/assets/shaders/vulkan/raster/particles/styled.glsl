// A particle as a shader of the user wants it (vec4 smoke(Smoke s); Renderer/Style). Only in the pipelines that have one
#include "../lib/shading.glsl"
vec4 Styled(vec4 c, float depth) {   // depth: metres in front of the camera
	vec4 w = F.InvViewProj * vec4(gl_FragCoord.xy * F.Viewport.zw * 2.0 - 1.0, 0.5, 1.0);
	vec3 p = w.xyz / w.w, view = ViewDir(p);
	p += view * (-(F.View * vec4(p, 1.0)).z - depth) / max(dot(view, vec3(F.View[0][2], F.View[1][2], F.View[2][2])), 1e-3);
	vec4 mine = LNX_STYLE_SMOKE(Smoke(p, view, c.rgb, c.a, Has(kAdditive) ? 1.0 : 0.0, gl_FragCoord.xy * LnxValues[0].w));
	return vec4(max(mine.rgb, vec3(0.0)), clamp(mine.a, 0.0, 1.0));
}
