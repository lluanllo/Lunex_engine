// Functions the code generated from a material graph calls (MaterialGraphCompiler). The same code runs in
// every renderer: OpenGL, the Vulkan raster and the path tracer. Before it the renderer defines LNX_NORMAL,
// LNX_POS, LNX_UV, LNX_VIEWPOS... (see the material templates of each renderer)

#include "core.glsl"
#include "image.glsl"
#include "noise.glsl"
#include "textures.glsl"
#include "atmosphere.glsl"
#include "math.glsl"
