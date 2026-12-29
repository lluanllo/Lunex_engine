// Fragment: the ribbon of a particle: soft at its sides, it fades to its end and where it goes into the scene

#include "common.glsl"
#ifdef STYLED
#include "styled.glsl"
#endif

layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vAcross;
layout(location = 2) in vec2 vDepth;
layout(location = 0) out vec4 oColor;
layout(location = 1) out int oEntity;

void main() {
	vec4 c = vColor;
	float a = 1.0 - abs(vAcross.x);
	c.a *= a * a * (3.0 - 2.0 * a) * (1.0 - vAcross.y);
	if (vDepth.y > 0.0) {
		float d = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).r;
		if (d < 1.0) c.a *= clamp((ViewDepthOf(d) - vDepth.x) * vDepth.y, 0.0, 1.0);
	}
	if (c.a < 0.004) discard;
#ifdef STYLED
	c = Styled(c, vDepth.x);
#endif
	oColor = Has(kLit) && !Has(kAdditive) ? vec4(c.rgb * c.a, c.a) : c;   // (premultiplied, as sprite.frag)
	oEntity = EM.Flags.y;
}
