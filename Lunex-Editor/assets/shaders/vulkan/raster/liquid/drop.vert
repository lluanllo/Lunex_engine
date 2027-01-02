// Vertex:
// A square for each drop, facing the eye
#include "../lib/frame.glsl"
#define LIQUID_DROPS readonly
#define LIQUID_STATE readonly
#include "liquid_draw.glsl"
layout(location = 0) out vec2 vAt;            // -1..1 over it
layout(location = 1) out vec3 vMiddle;        // in the view
layout(location = 2) out vec2 vDrop;          // radius, foam
void main() {
#ifdef SHADOW
	Drop d = P[Live[gl_VertexIndex / 6 * int(S.Every)]];
#else
	Drop d = P[Live[gl_VertexIndex / 6]];
#endif
	gl_Position = vec4(0.0, 0.0, -10.0, 1.0);
	vAt = vMiddle.xy = vDrop = vec2(0.0);
	vMiddle.z = 0.0;
	if (d.At.w < 0.0) return;
	float full = floor(d.At.w) / 15.0;
	// (a drop that flies alone is small: what is together has to be closed)
	float r = D.Liquid[4].w * mix(0.35, 1.0, smoothstep(0.03, 0.4, full));
#ifdef SHADOW   // seen from the sun
	const vec2 kSides[6] = vec2[6](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
	vMiddle = (F.SmokeMap * (D.ToWorld * vec4(d.At.xyz, 1.0))).xyz;
	vAt = kSides[gl_VertexIndex % 6];
	r *= pow(float(S.Every), 1.0 / 3.0);
	vDrop = vec2(r, fract(d.At.w));
	gl_Position = vec4(vMiddle.xy + vAt * r * length(vec3(F.SmokeMap[0][0], F.SmokeMap[1][0], F.SmokeMap[2][0])), 0.0, 1.0);
	return;
#endif
	vec3 v = (F.View * (D.ToWorld * vec4(d.At.xyz, 1.0))).xyz;
	if (F.Proj[3][3] == 0.0 && -v.z < r * 1.5) return;
	const vec2 kCorners[6] = vec2[6](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
	vAt = kCorners[gl_VertexIndex % 6];
	vMiddle = v;
	vDrop = vec2(r, fract(d.At.w));
	gl_Position = F.Proj * vec4(v.xy + vAt * r, v.z, 1.0);
	gl_Position.xy += F.Jitter.xy * gl_Position.w;
}
