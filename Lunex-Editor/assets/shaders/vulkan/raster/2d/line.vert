// Vertex: lines of Renderer2D

#include "common.glsl"

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aColor;
layout(location = 2) in int aEntity;
layout(location = 0) out vec4 vColor;
layout(location = 1) out flat int vEntity;
void main() {
	vColor = aColor; vEntity = aEntity;
	gl_Position = P2.ViewProj * vec4(aPos, 1.0);
}
