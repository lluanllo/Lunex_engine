#version 450 core
// An effect of the user over the image (Style/StylePass): the renderer puts its code at the mark

#ifdef VERTEX
layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec2 a_TexCoords;
layout(location = 0) out vec2 v_TexCoords;
void main() { v_TexCoords = a_TexCoords; gl_Position = vec4(a_Position, 1.0); }
#elif defined(FRAGMENT)

layout(location = 0) in vec2 v_TexCoords;
layout(location = 0) out vec4 FragColor;
layout(std140, binding = 12) uniform LnxStyle { vec4 LnxValues[64]; };
layout(binding = 0) uniform sampler2D LnxColor;
layout(binding = 1) uniform sampler2D LnxDepth;
layout(binding = 2) uniform sampler2D LnxNormal;
layout(binding = 20) uniform sampler2D LnxTexture0;
layout(binding = 21) uniform sampler2D LnxTexture1;
layout(binding = 22) uniform sampler2D LnxTexture2;
layout(binding = 23) uniform sampler2D LnxTexture3;
const float PI = 3.14159265359;
vec3 LnxReadNormal(vec2 uv) { return textureLod(LnxNormal, uv, 0.0).xyz * 2.0 - 1.0; }
#include "../../shared/style/post.glsl"

// @LNX_STYLE@

void main() { FragColor = vec4(max(my_post(v_TexCoords), vec3(0.0)), texture(LnxColor, v_TexCoords).a); }
#endif
