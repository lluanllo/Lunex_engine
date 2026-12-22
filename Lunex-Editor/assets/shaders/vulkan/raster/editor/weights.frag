// Fragment:
// Weight paint view: Blender's weight ramp (blue 0 -> cyan -> green -> yellow -> red 1),
// lit by the view direction so the shape reads. P.Material bit 16: zero weights drawn black

#include "../lib/common.glsl"

layout(location = 0) in float vWeight;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec3 vPos;
layout(location = 0) out vec4 oColor;
layout(location = 1) out int oEntity;

vec3 WeightRamp(float w) {
	w = clamp(w, 0.0, 1.0);
	const vec3 c0 = vec3(0.0, 0.0, 1.0), c1 = vec3(0.0, 1.0, 1.0), c2 = vec3(0.0, 1.0, 0.0), c3 = vec3(1.0, 1.0, 0.0), c4 = vec3(1.0, 0.0, 0.0);
	if (w < 0.25) return mix(c0, c1, w / 0.25);
	if (w < 0.5) return mix(c1, c2, (w - 0.25) / 0.25);
	if (w < 0.75) return mix(c2, c3, (w - 0.5) / 0.25);
	return mix(c3, c4, (w - 0.75) / 0.25);
}

void main() {
	vec3 color = WeightRamp(vWeight);
	if ((P.Material & 0x10000) != 0 && vWeight <= 0.0) color = vec3(0.0);
	const vec3 toEye = normalize(F.CamPos.xyz - vPos);
	const float facing = abs(dot(normalize(vNormal), toEye));
	oColor = vec4(color * (0.45 + 0.55 * facing), 1.0);
	oEntity = P.Entity;
}
