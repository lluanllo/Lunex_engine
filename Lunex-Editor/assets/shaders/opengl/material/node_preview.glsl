// Node preview of the material editor (OpenGL): a flat UV plane, Generated = (u, v, 0), Normal = +Z
// (like the flat previews of Blender). The code of the node replaces the @LNX_GRAPH_CODE@ line.
// Compiled with: VERTEX | FRAGMENT, LNX_MATERIAL_GRAPH (see MaterialGraphPreview.cpp)

#ifdef VERTEX
layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec2 a_TexCoords;
layout(location = 0) out vec2 v_UV;
void main() {
	v_UV = a_TexCoords;
	gl_Position = vec4(a_Position, 1.0);
}
#elif defined(FRAGMENT)
layout(location = 0) in vec2 v_UV;
layout(location = 0) out vec4 o_Color;

#define LNX_UV v_UV
#define LNX_UV1 v_UV
#define LNX_COLOR vec4(1.0)
#define LNX_POS vec3(v_UV, 0.0)
#define LNX_NORMAL vec3(0.0, 0.0, 1.0)
#define LNX_TBN mat3(1.0)
#define LNX_VIEWPOS vec3(0.5, 0.5, 2.0)
#define LNX_VIEW mat4(1.0)
#define LNX_VIEWPROJ mat4(1.0)
#define LNX_MODEL mat4(1.0)
#define LNX_MODEL_INV mat4(1.0)
#define LNX_OBJECT_ID 0.0
#define LNX_OBJPOS LNX_POS

vec3 lnx_light(vec3 albedo, float metallic, float roughness, float specular, vec3 N, float ao) {
	vec3 L = normalize(vec3(0.4, 0.5, 0.8));
	return albedo * (1.0 - metallic) * (0.25 + 0.75 * max(dot(N, L), 0.0)) * ao;
}

layout(std140, binding = 11) uniform GraphParams {
	vec4 u_GraphParams[512];   // [0].x = time, [0].y = node to preview
};
layout (binding = 0) uniform sampler2D u_GraphTex0;
layout (binding = 1) uniform sampler2D u_GraphTex1;
layout (binding = 2) uniform sampler2D u_GraphTex2;
layout (binding = 3) uniform sampler2D u_GraphTex3;
layout (binding = 4) uniform sampler2D u_GraphTex4;
layout (binding = 5) uniform sampler2D u_GraphTex5;
layout (binding = 6) uniform sampler2D u_GraphTex6;
layout (binding = 7) uniform sampler2D u_GraphTex7;
layout (binding = 12) uniform sampler2D u_GraphTex8;
layout (binding = 13) uniform sampler2D u_GraphTex9;
layout (binding = 14) uniform sampler2D u_GraphTex10;
layout (binding = 15) uniform sampler2D u_GraphTex11;

// @LNX_GRAPH_CODE@

void main() {
	vec4 c = lnx_preview(int(u_GraphParams[0].y + 0.5));
	// Display transform (linear -> sRGB), like Blender's previews
	vec3 rgb = pow(clamp(c.rgb, 0.0, 1.0), vec3(1.0 / 2.2));
	o_Color = vec4(rgb, 1.0);
}
#endif
