// Post-processing:
// Post-processing (own layout: set 0 = up to 2 textures, params in push constants)

#version 450
layout(set = 0, binding = 0) uniform sampler2D tSrc;
layout(set = 0, binding = 1) uniform sampler2D tSrc2;
layout(set = 0, binding = 2) uniform sampler2D tSrc3;
// (from White on, only the tone mapping has them: color_grade.glsl)
layout(push_constant) uniform PostParams { vec4 A; vec4 B; vec4 C; ivec4 Flags; vec4 White; vec4 Shadows; vec4 Mids; vec4 Highlights; } PP;
layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;
