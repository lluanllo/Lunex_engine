// Vertex: quads of Renderer2D

#include "common.glsl"

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aColor;
layout(location = 2) in vec2 aUV;
layout(location = 3) in float aTexIndex;
layout(location = 4) in float aTiling;
layout(location = 5) in int aEntity;
layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUV;
layout(location = 2) out float vTexIndex;
layout(location = 3) out float vTiling;
layout(location = 4) out flat int vEntity;
void main() {
	vColor = aColor; vUV = aUV; vTexIndex = aTexIndex; vTiling = aTiling; vEntity = aEntity;
	gl_Position = P2.ViewProj * vec4(aPos, 1.0);
}
