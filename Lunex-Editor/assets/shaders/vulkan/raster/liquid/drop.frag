// Fragment: a drop as a ball: how far its surface is, or (THICK) how much of it the eye goes through
#include "../lib/frame.glsl"
#define LIQUID_DROPS readonly
#include "liquid_draw.glsl"
layout(location = 0) in vec2 vAt;
layout(location = 1) in vec3 vMiddle;
layout(location = 2) in vec2 vDrop;
#ifdef THICK
layout(location = 0) out vec4 oThick;
#else
layout(location = 0) out float oDistance;
layout(depth_less) out float gl_FragDepth;
#endif
void main() {
	float k = dot(vAt, vAt);
	if (k > 1.0) discard;
	float bulge = sqrt(1.0 - k) * vDrop.x, away = -vMiddle.z - bulge, depth = DepthOf(away);
	if (depth >= textureLod(tDepth, gl_FragCoord.xy / vec2(PP.A.yz) * (PP.A.w == 0 ? 1.0 : 2.0), 0.0).r) discard;
#ifdef THICK
	// (the balls overlap: eight of 0.62 cells in each cell are as thick as it is with this share)
	float meters = 2.0 * bulge * 0.14, front = textureLod(tDistance, gl_FragCoord.xy * 2.0 / vec2(PP.A.yz), 0.0).r;
	// (foam is white where it is seen: under the surface the water closes over it)
	oThick = vec4(meters, meters * vDrop.y * exp(-max(away - front, 0.0) / (3.0 * D.Liquid[4].w)), 0.0, 1.0);
#else
	oDistance = away;
	gl_FragDepth = depth;
#endif
}
