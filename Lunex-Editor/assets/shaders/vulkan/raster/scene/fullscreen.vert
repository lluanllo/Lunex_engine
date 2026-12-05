// Vertex:
// Fullscreen triangle

#include "../lib/common.glsl"

layout(location = 0) out vec2 vNDC;
void main() {
	vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
	vNDC = p * 2.0 - 1.0;
	gl_Position = vec4(vNDC, 1.0, 1.0);
}
