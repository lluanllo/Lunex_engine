#version 450 core
// Water over the lit opaque scene (../../shared/water.glsl: how it looks). Look.Grid.z == 2: instead of the sheet, what it
// does to the view of an eye that is in it

#ifdef VERTEX
#define WATER_VERTEX
#else
#define WATER_FRAGMENT
// (first: a shader of the user in it may say how water looks)
#include "../lib/direct_lighting.glsl"
#include "../lib/ibl.glsl"
#endif
#include "../../shared/water.glsl"
layout(std430, binding = 7) readonly buffer WaterSheetData { WaterLook Look; WaterVertex Vert[]; };

#ifdef VERTEX

layout(std140, binding = 0) uniform Camera { mat4 u_ViewProjection; mat4 u_View; mat4 u_Projection; vec3 u_ViewPos; float _cameraPad; };

layout(location = 0) out vec3 vPos;
layout(location = 1) out vec3 vAcross;
layout(location = 2) out vec3 vAlong;
layout(location = 3) out vec4 vAt;       // metres across and along, m/s across and along
layout(location = 4) out vec3 vFoam;     // foam, depth, metres to an end

vec3 At(ivec2 c) {
	if (Look.Grid.z == 1) c.x = (c.x + Look.Grid.x - 1) % (Look.Grid.x - 1);   // (its last line of vertices is the first one)
	c = clamp(c, ivec2(0), Look.Grid.xy - 1);
	return Vert[c.y * Look.Grid.x + c.x].Position.xyz;
}

void main() {
	if (Look.Grid.z == 2) {
		vPos = vAcross = vAlong = vec3(0.0);
		vAt = vec4(0.0);
		vFoam = vec3(0.0);
		gl_Position = vec4(vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0, 0.0, 1.0);
		return;
	}
	ivec2 c = WaterCorner(gl_VertexIndex, Look.Grid);
	WaterVertex v = Vert[c.y * Look.Grid.x + c.x];
	vPos = v.Position.xyz;
	vAcross = At(c + ivec2(1, 0)) - At(c - ivec2(1, 0));
	vAlong = At(c + ivec2(0, 1)) - At(c - ivec2(0, 1));
	vAt = vec4(float(c.x) * Look.More.z, v.Flow.z, v.Flow.xy);
	vFoam = vec3(v.Position.w, v.Flow.w, WaterEnds(c, Look.Grid, Vert[Look.Grid.x].Flow.z - Vert[0].Flow.z));
	gl_Position = u_ViewProjection * vec4(vPos, 1.0);
}

#elif defined(FRAGMENT)

layout(std140, binding = 0) uniform Camera { mat4 u_ViewProjection; mat4 u_View; mat4 u_Projection; vec3 u_ViewPos; float _cameraPad; } lnx_cam;
layout(binding = 16) uniform sampler2D u_SceneColor;
layout(binding = 0) uniform sampler2D u_Depth;   // of what it is drawn over

vec4 waterTraced(vec2 uv, float away) { return vec4(-1.0); }
vec3 waterBehind(vec2 uv, float lod) { return textureLod(u_SceneColor, uv, lod).rgb; }
mat4 gFromClip;
vec4 waterGround(vec2 uv) {
	float d = textureLod(u_Depth, uv, 0.0).r;
	vec4 w = gFromClip * vec4(vec3(uv, d) * 2.0 - 1.0, 1.0);
	return vec4(w.xyz / w.w, d < 1.0 ? 1.0 : 0.0);
}
vec2 waterProject(vec3 p) { vec4 c = lnx_cam.u_ViewProjection * vec4(p, 1.0); return c.xy / max(c.w, 1e-4) * 0.5 + 0.5; }
float waterAway(vec3 p) { return -(lnx_cam.u_View * vec4(p, 1.0)).z; }
vec3 waterNear(vec2 uv) { vec4 w = gFromClip * vec4(uv * 2.0 - 1.0, -1.0, 1.0); return w.xyz / w.w; }
vec4 waterSun(vec3 p) {
	uint first;
	int count = ClusterLights(p, first);
	for (int k = 0; k < count; k++) {
		int i = ClusterLight(first, k);
		LightData light = u_Lights[i];
		if (int(light.Position.w) != 0) continue;
		vec3 L = normalize(-light.Direction.xyz);
		int shadow = light.Params.z > 0.5 ? FindShadowForLight(i) : -1;
		return vec4(L, shadow >= 0 ? CalculateDirectionalShadowAtDepth(shadow, p, L, waterAway(p)) : 1.0);
	}
	return vec4(0.0);
}
vec3 waterLit(vec3 P, vec3 N, vec3 V, vec3 albedo, float roughness, out vec3 mirror, out vec3 weight) {
	vec3 F0 = vec3(0.02);
	roughness = max(roughness, 0.045);
	vec3 lit = CalculateDirectLighting(N, V, F0, albedo, 0.0, roughness, P, 1.0, waterAway(P), vec3(0.0), 0.0);
	// (what it adds for the reflection is what it adds to black)
	bool sky = u_UseIBL != 0;
	mirror = sky ? CalculateIBLAmbient(N, V, F0, vec3(0.0), 0.0, roughness, 1.0) : CalculateFallbackAmbient(N, V, F0, vec3(0.0), 0.0, roughness, 1.0);
#ifdef LNX_STYLE_AMBIENT
	lit += StyledAmbient(N, V, F0, albedo, 0.0, roughness, 1.0, P);
#else
	lit += (sky ? CalculateIBLAmbient(N, V, F0, albedo, 0.0, roughness, 1.0) : CalculateFallbackAmbient(N, V, F0, albedo, 0.0, roughness, 1.0)) - mirror;
#endif
#ifdef LNX_STYLE_FINISH
	lit = LNX_STYLE_FINISH(StyledSurface(P, N, V, albedo, F0, 0.0, roughness, 1.0), lit);
#endif
	weight = F_SchlickRoughness(max(dot(N, V), 0.0), F0, roughness);
	return lit + mirror;
}

layout(location = 0) in vec3 vPos;
layout(location = 1) in vec3 vAcross;
layout(location = 2) in vec3 vAlong;
layout(location = 3) in vec4 vAt;
layout(location = 4) in vec3 vFoam;
layout(location = 0) out vec4 FragColor;
layout(location = 1) out int o_EntityID;

void main() {
	gFromClip = inverse(lnx_cam.u_ViewProjection);
	vec2 uv = gl_FragCoord.xy / vec2(textureSize(u_SceneColor, 0));
	o_EntityID = Look.Grid.w;
	if (Look.Grid.z == 2) {
		FragColor = WaterInside(Look, lnx_cam.u_ViewPos, waterGround(uv), uv);
		return;
	}
	WaterPoint w;
	w.P = vPos;
	w.V = lnx_cam.u_Projection[3][3] > 0.5 ? normalize(vec3(lnx_cam.u_View[0][2], lnx_cam.u_View[1][2], lnx_cam.u_View[2][2])) : normalize(lnx_cam.u_ViewPos - vPos);
	w.Across = normalize(vAcross);
	w.Along = normalize(vAlong);
	w.At = vAt.xy;
	w.Flow = vAt.zw;
	w.Foam = vFoam.x;
	w.Depth = vFoam.y;
	w.Ends = vFoam.z;
	w.UV = uv;
	FragColor = ShadeWater(Look, w);
}

#endif
