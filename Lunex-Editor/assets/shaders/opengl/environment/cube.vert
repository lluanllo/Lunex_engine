// Vertex: unit cube seen from its centre, one face of the cube map per draw

#version 450 core
layout (location = 0) in vec3 a_Position;
out vec3 v_LocalPos;
uniform mat4 u_Projection;
uniform mat4 u_View;
void main() {
	v_LocalPos = a_Position;
	gl_Position = u_Projection * u_View * vec4(a_Position, 1.0);
}
