// Vertex:
// The box of a gas domain: its back faces, so that it is drawn with the camera inside too

#include "../lib/frame.glsl"
#define GAS_BRICKS readonly
#include "gas_common.glsl"

layout(location = 0) out vec3 vWorld;
void main() {
	int face = gl_VertexIndex / 6, i = gl_VertexIndex % 6, a = face / 2;
	const vec2 corners[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 0), vec2(1, 1), vec2(0, 1));
	vec2 q = corners[i];
	vec3 p;
	p[a] = float(face & 1);
	p[(a + 1) % 3] = q.x;
	p[(a + 2) % 3] = q.y;
	vWorld = (D.ToWorld * vec4(p * vec3(D.Size.xyz), 1.0)).xyz;
#ifdef SHADOW   // seen from the sun, where its light leaves the box
	gl_Position = vec4((F.SmokeMap * vec4(vWorld, 1.0)).xy, 0.0, 1.0);
	if (D.Sun[a] * ((face & 1) != 0 ? 1.0 : -1.0) >= 0.0) gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
	return;
#endif
	gl_Position = F.ViewProj * vec4(vWorld, 1.0);
	gl_Position.z = 0.0;   // (neither the near nor the far plane cuts it)
	vec3 eye = (D.ToGrid * vec4(F.CamPos.xyz, 1.0)).xyz;
	bool away = (face & 1) != 0 ? eye[a] < float(D.Size[a]) : eye[a] > 0.0;
	if (F.Proj[3][3] > 0.5) away = (mat3(D.ToGrid) * ViewDir(vWorld))[a] * ((face & 1) != 0 ? 1.0 : -1.0) < 0.0;   // (parallel rays)
	if (!away) gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
}
