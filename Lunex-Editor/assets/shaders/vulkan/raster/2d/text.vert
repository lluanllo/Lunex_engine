// Vertex: text glyphs of Renderer2D

#include "common.glsl"

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aColor;
layout(location = 2) in vec2 aUV;
layout(location = 3) in float aTexIndex;
layout(location = 4) in int aEntity;
layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUV;
layout(location = 2) out flat int vTexIndex;
layout(location = 3) out flat int vEntity;
void main() {
	vColor = aColor; vUV = aUV; vTexIndex = int(aTexIndex + 0.5); vEntity = aEntity;
	gl_Position = P2.ViewProj * vec4(aPos, 1.0);
}
