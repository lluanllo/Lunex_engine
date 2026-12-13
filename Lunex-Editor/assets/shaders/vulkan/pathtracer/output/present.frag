// Raster: the path traced image, entity IDs and depth into the attachments of the viewport

#version 450
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 oColor;
layout(location = 1) out int oEntity;
layout(set = 0, binding = 0) uniform sampler2D uColor;
layout(set = 0, binding = 1) uniform sampler2D uAux;
layout(push_constant) uniform Push { vec4 A; vec4 B; vec4 C; ivec4 Flags; } P;
void main() {
	oColor = textureLod(uColor, vUV, 0.0);
	vec2 aux = texelFetch(uAux, ivec2(vUV * P.A.xy), 0).rg;   // (traced size)
	gl_FragDepth = aux.r;
	oEntity = floatBitsToInt(aux.g);
}
