// Fragment: a particle: its texture (or a soft disc), broken up by noise, that fades where it goes into the scene

#include "common.glsl"
#ifdef STYLED
#include "styled.glsl"
#endif

layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vCorner;
layout(location = 2) in vec3 vDepth;
layout(location = 3) in flat vec3 vRandom;
layout(location = 4) in flat vec3 vLight;
layout(location = 0) out vec4 oColor;
#ifndef SHADOW
layout(location = 1) out int oEntity;
#endif

vec4 SheetFrame(vec2 uv, float frame, vec2 dx, vec2 dy) {
	vec2 cells = EM.Sheet.xy;
	float i = mod(frame, cells.x * cells.y);
	vec2 cell = vec2(mod(i, cells.x), cells.y - 1.0 - floor(i / cells.x));   // (the first one is at the top left)
	return textureGrad(uSprite, (cell + uv) / cells, dx / cells, dy / cells);
}

void main() {
	vec2 uv = vCorner * 0.5 + 0.5;
	vec4 c = vColor;
	if (Has(kTexture)) {
		if (EM.Sheet.x * EM.Sheet.y > 1.5) {
			vec2 dx = dFdx(uv), dy = dFdy(uv);
			float count = EM.Sheet.x * EM.Sheet.y;
			float frame = vDepth.z * EM.Sheet.z * count + (EM.Sheet.w > 0.5 ? floor(vRandom.x * count) : 0.0);
			// (played once: the last frame stays instead of turning into the first)
			float next = EM.Sheet.w < 0.5 && EM.Sheet.z <= 1.0 ? min(floor(frame) + 1.0, count - 1.0) : floor(frame) + 1.0;
			if (EM.Sheet.w < 0.5 && EM.Sheet.z <= 1.0) frame = min(frame, count - 1.0);
			c *= mix(SheetFrame(uv, floor(frame), dx, dy), SheetFrame(uv, next, dx, dy), fract(frame));
		}
		else c *= texture(uSprite, uv);
	}
	else {
		float a = 1.0 - length(vCorner);
		if (a <= 0.0) discard;
		c.a *= a * a * (3.0 - 2.0 * a);
	}
	float shade = 1.0;
	// Shaded as a ball: brighter on the side its light comes from
	if (Has(kLit)) shade += 0.85 * dot(vec3(vCorner, sqrt(max(1.0 - dot(vCorner, vCorner), 0.0))), vLight);
	if (EM.Look.y > 0.0) {
		// Two layers of noise that slide over each other eat it from its thin parts, more as it ages
		vec2 coarse = uv * 0.35 + vRandom.xy + vDepth.z * vec2(0.05, -0.12);
		float n = texture(uNoise, coarse).r * 0.65 +
			texture(uNoise, uv * 0.8 + vRandom.yz + vDepth.z * vec2(-0.1, -0.2)).r * 0.35;
		float cut = EM.Look.y * mix(0.55, 1.0, vDepth.z), body = clamp(1.0 - length(vCorner), 0.0, 1.0);
		c.a *= smoothstep(cut - 0.14, cut + 0.2, n * 0.9 + body * 0.6);
		// (and with the relief of the noise: how much it goes down toward the light)
		if (Has(kLit)) shade += 1.6 * (texture(uNoise, coarse).r - texture(uNoise, coarse + vLight.xy * 0.05).r);
	}
#ifdef SHADOW
	// How much of the sun's light it stops, times 1, its depth and its square. Each stands for as many as were left out
	float stops = -log(1.0 - min(c.a, 0.97)) * float(PP.Info.y);
	if (stops < 1e-3) discard;
	oColor = vec4(stops * vec3(1.0, vDepth.x, vDepth.x * vDepth.x), 1.0);
#else
	if (vDepth.y > 0.0) {
		float d = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).r;
		if (d < 1.0) c.a *= clamp((ViewDepthOf(d) - vDepth.x) * vDepth.y, 0.0, 1.0);
	}
	if (c.a < 0.004) discard;
	c.rgb *= max(shade, 0.05);
#ifdef STYLED
	c = Styled(c, vDepth.x);
#endif
	oColor = Has(kLit) && !Has(kAdditive) ? vec4(c.rgb * c.a, c.a) : c;   // (premultiplied: light on smoke is not a glow)
	oEntity = EM.Flags.y;
#endif
}
