// Fragment:
// An effect of the user over the image (Style/StyleRenderer): the renderer puts its code at the mark
#version 450

layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;
layout(set = 0, binding = 0) uniform LnxStyle { vec4 LnxValues[64]; };
layout(set = 0, binding = 1) uniform sampler2D LnxColor;
layout(set = 0, binding = 2) uniform sampler2D LnxDepth;
layout(set = 0, binding = 3) uniform sampler2D LnxNormal;
layout(set = 0, binding = 4) uniform sampler2D LnxTexture0;
layout(set = 0, binding = 5) uniform sampler2D LnxTexture1;
layout(set = 0, binding = 6) uniform sampler2D LnxTexture2;
layout(set = 0, binding = 7) uniform sampler2D LnxTexture3;
const float PI = 3.14159265359;
vec3 LnxReadNormal(vec2 uv) { return textureLod(LnxNormal, uv, 0.0).xyz + vec3(0.0, 1e-6, 0.0); }
#include "../../../shared/style/post.glsl"

// @LNX_STYLE@

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	oColor = vec4(max(my_post(uv), vec3(0.0)), texture(LnxColor, uv).a);   // (alpha: what of it glows)
}
