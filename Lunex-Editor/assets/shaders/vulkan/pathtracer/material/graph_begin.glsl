// Start of a material made with nodes. The renderer appends the code generated from the graph
// and then hit_main.glsl (see VulkanPathTracer: Request).
// Compiled with: PT_TRACE, STAGE_CHIT | STAGE_AHIT | STAGE_SHADOW | STAGE_CALL, BLENDED, DERIVATIVES

#include "../lib/common.glsl"
#include "header.glsl"
#include "graph_inputs.glsl"
#include "shader_to_rgb.glsl"
#include "graph_samplers.glsl"
