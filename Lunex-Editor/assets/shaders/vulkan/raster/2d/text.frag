// Fragment: text glyphs of Renderer2D. The atlas holds a signed distance in alpha (0.5 on the
// outline): coverage from how fast it changes on screen, sharp at any size and distance

#include "common.glsl"

layout(set = 0, binding = 0) uniform sampler2D uTex[32];
layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vUV;
layout(location = 2) in flat int vTexIndex;
layout(location = 3) in flat int vEntity;
layout(location = 0) out vec4 oColor;
layout(location = 1) out int oEntity;
// (atlases have one level: no derivatives needed inside the switch)
#define T(i) case i: d = textureLod(uTex[i], vUV, 0.0).a; break;
void main() {
	float d = 0.0;
	switch (vTexIndex) {
		T(0) T(1) T(2) T(3) T(4) T(5) T(6) T(7) T(8) T(9) T(10) T(11) T(12) T(13) T(14) T(15)
		T(16) T(17) T(18) T(19) T(20) T(21) T(22) T(23) T(24) T(25) T(26) T(27) T(28) T(29) T(30) T(31)
	}
	float coverage = clamp((d - 0.5) / max(fwidth(d), 1e-4) + 0.5, 0.0, 1.0);
	if (coverage * vColor.a < 0.01) discard;
	oColor = vec4(vColor.rgb, vColor.a * coverage);
	oEntity = vEntity;
}
