// Fragment:
// Wireframe view. P.Material: bit 0 selected, bit 1 see-through (wires only, light on dark)

#include "../lib/common.glsl"

layout(location = 0) out vec4 oColor;
void main() {
	if ((P.Material & 1) != 0) oColor = vec4(1.0, 0.62, 0.2, 1.0);
	else if ((P.Material & 2) != 0) oColor = vec4(0.78, 0.78, 0.8, 0.9);
	else oColor = vec4(0.02, 0.02, 0.02, 0.55);
}
