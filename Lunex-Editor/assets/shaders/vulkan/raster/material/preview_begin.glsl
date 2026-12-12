// Start of a node preview of the material editor. The renderer appends the code generated
// for the node and then preview_end.glsl.

#version 450
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 oColor;
layout(push_constant) uniform Push { mat4 Model; int Material; int Entity; int BoneOffset; int Skinned; } P;
#define LNX_UV vUV
#define LNX_UV1 vUV
#define LNX_COLOR vec4(1.0)
#define LNX_POS vec3(vUV, 0.0)
#define LNX_NORMAL vec3(0.0, 0.0, 1.0)
#define LNX_TBN mat3(1.0)
#define LNX_VIEWPOS vec3(0.5, 0.5, 2.0)
#define LNX_VIEW mat4(1.0)
#define LNX_VIEWPROJ mat4(1.0)
#define LNX_MODEL mat4(1.0)
#define LNX_MODEL_INV mat4(1.0)
#define LNX_OBJECT_ID 0.0
#define LNX_OBJPOS LNX_POS
#define LNX_MATERIAL_GRAPH
vec3 lnx_light(vec3 albedo, float metallic, float roughness, float specular, vec3 N, float ao) {
	vec3 L = normalize(vec3(0.4, 0.5, 0.8));
	return albedo * (1.0 - metallic) * (0.25 + 0.75 * max(dot(N, L), 0.0)) * ao;
}
layout(set = 2, binding = 0, std430) readonly buffer GraphParams { vec4 u_GraphParams[]; };
layout(set = 1, binding = 0) uniform sampler2D u_GraphTex0;
layout(set = 1, binding = 1) uniform sampler2D u_GraphTex1;
layout(set = 1, binding = 2) uniform sampler2D u_GraphTex2;
layout(set = 1, binding = 3) uniform sampler2D u_GraphTex3;
layout(set = 1, binding = 4) uniform sampler2D u_GraphTex4;
layout(set = 1, binding = 5) uniform sampler2D u_GraphTex5;
layout(set = 1, binding = 6) uniform sampler2D u_GraphTex6;
layout(set = 1, binding = 7) uniform sampler2D u_GraphTex7;
layout(set = 1, binding = 8) uniform sampler2D u_GraphTex8;
layout(set = 1, binding = 9) uniform sampler2D u_GraphTex9;
layout(set = 1, binding = 10) uniform sampler2D u_GraphTex10;
layout(set = 1, binding = 11) uniform sampler2D u_GraphTex11;
