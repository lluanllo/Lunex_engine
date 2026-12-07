// Start of the world bake: the renderer appends the code of the World graph and then world_end.glsl.
// Each pixel is one direction of the equirect the sky is kept in: u turns around +Y (atan(z, x)),
// v goes from straight up (row 0) to straight down. The push constants carry the size of the image
// (Material = width, Entity = height).

#version 450
layout(location = 0) out vec4 oColor;
layout(push_constant) uniform Push { mat4 Model; int Material; int Entity; int BoneOffset; int Skinned; } P;

vec2 lnx_sky_uv() { return gl_FragCoord.xy / vec2(float(P.Material), float(P.Entity)); }
vec3 lnx_sky_dir() {
	vec2 uv = lnx_sky_uv();
	float phi = (uv.x - 0.5) * 6.28318530718, theta = uv.y * 3.14159265359;
	return vec3(cos(phi) * sin(theta), cos(theta), sin(phi) * sin(theta));
}

// A world is seen from its centre: the position and the normal are the direction, the viewer sits at the origin
#define LNX_UV lnx_sky_uv()
#define LNX_UV1 lnx_sky_uv()
#define LNX_COLOR vec4(1.0)
#define LNX_POS lnx_sky_dir()
#define LNX_NORMAL lnx_sky_dir()
#define LNX_TBN mat3(1.0)
#define LNX_VIEWPOS vec3(0.0)
#define LNX_VIEW mat4(1.0)
#define LNX_VIEWPROJ mat4(1.0)
#define LNX_MODEL mat4(1.0)
#define LNX_MODEL_INV mat4(1.0)
#define LNX_OBJECT_ID 0.0
#define LNX_OBJPOS LNX_POS
#define LNX_MATERIAL_GRAPH
vec3 lnx_light(vec3 albedo, float metallic, float roughness, float specular, vec3 N, float ao) { return vec3(0.0); }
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
