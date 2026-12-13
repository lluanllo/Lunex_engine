// Fragment: lines of Renderer2D

#include "common.glsl"

layout(location = 0) in vec4 vColor;
layout(location = 1) in flat int vEntity;
layout(location = 0) out vec4 oColor;
layout(location = 1) out int oEntity;
void main() { oColor = vColor; oEntity = vEntity; }
