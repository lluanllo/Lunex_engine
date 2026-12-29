#version 460 core
// Eye adaptation: how many samples of the scene fall in each stop of luminance (Renderer/PostProcess/EyePass.h)

#ifdef COMPUTE

layout(binding = 0) uniform sampler2D tHDR;
layout(std430, binding = 7) buffer Histogram { uint Bins[]; };
layout(std140, binding = 0) uniform Params { ivec2 Samples; float MinStop, MaxStop; } P;

#include "../../shared/eye_histogram.glsl"

#endif
