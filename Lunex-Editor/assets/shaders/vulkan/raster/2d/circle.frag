// Fragment: circles of Renderer2D

#include "common.glsl"

layout(location = 0) in vec3 vLocal;
layout(location = 1) in vec4 vColor;
layout(location = 2) in float vThickness;
layout(location = 3) in float vFade;
layout(location = 4) in flat int vEntity;
layout(location = 0) out vec4 oColor;
layout(location = 1) out int oEntity;
void main() {
	float d = 1.0 - length(vLocal);
	float circle = smoothstep(0.0, vFade, d) * smoothstep(vThickness + vFade, vThickness, d);
	if (circle == 0.0) discard;
	oColor = vec4(vColor.rgb, vColor.a * circle);
	oEntity = vEntity;
}
