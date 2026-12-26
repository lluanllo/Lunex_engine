// What the four steps of the fog grid share (raster/lib/fog_grid.glsl): one set of images and one push

#include "../lib/frame.glsl"

layout(set = 1, binding = 0, r32f) uniform image2D uReach;
layout(set = 1, binding = 1, rgba16f) uniform image3D uLight;   // this frame's samples; fog_integrate.comp writes the fog over them
layout(set = 1, binding = 2, rgba16f) uniform writeonly image3D uHistoryOut;
layout(set = 1, binding = 3) uniform sampler3D uHistory;   // of the last frame
layout(set = 1, binding = 4) uniform sampler2D uDepth;
layout(push_constant) uniform Params {
	ivec4 Grid;             // columns, rows, slices, pixels per column
	ivec4 Info;             // x frame, y 1 = depth holds GL z, z 1 = the history can be used
	mat4 PrevInvViewProj;
} PP;

#define FOG_GRID PP.Grid
#define FOG_GL_DEPTH (PP.Info.y != 0)
#include "../lib/fog_grid.glsl"
