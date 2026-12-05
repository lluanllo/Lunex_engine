// Vertex: circles of Renderer2D

#include "common.glsl"

layout(location = 0) in vec3 aWorld;
layout(location = 1) in vec3 aLocal;
layout(location = 2) in vec4 aColor;
layout(location = 3) in float aThickness;
layout(location = 4) in float aFade;
layout(location = 5) in int aEntity;
layout(location = 0) out vec3 vLocal;
layout(location = 1) out vec4 vColor;
layout(location = 2) out float vThickness;
layout(location = 3) out float vFade;
layout(location = 4) out flat int vEntity;
void main() {
	vLocal = aLocal; vColor = aColor; vThickness = aThickness; vFade = aFade; vEntity = aEntity;
	gl_Position = P2.ViewProj * vec4(aWorld, 1.0);
}
