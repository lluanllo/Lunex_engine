// Fragment:
// Light shafts of the sun (half resolution): from each pixel toward the sun's place on the screen,
// the sky seen along the way (nothing drawn in front, depth = far) adds the sun's light, fainter
// with each step and away from the sun. Added onto the HDR image by add_filtered.frag.
// A: sun uv, length of the march (fraction of the way to the sun), decay per sample
// B: sun color x strength, aspect (width / height)  Flags.x: samples  tSrc: depth

#include "common.glsl"

float IGN(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	int n = clamp(PP.Flags.x, 8, 128);
	vec2 delta = (PP.A.xy - uv) * PP.A.z / float(n);
	vec2 p = uv + delta * IGN(gl_FragCoord.xy);
	float light = 1.0, sum = 0.0;
	for (int i = 0; i < n; i++) {
		bool inside = all(greaterThanEqual(p, vec2(0.0))) && all(lessThanEqual(p, vec2(1.0)));
		if (inside && textureLod(tSrc, p, 0.0).r >= 1.0) {
			vec2 d = (p - PP.A.xy) * vec2(PP.B.w, 1.0);
			sum += light * exp(-dot(d, d) * 40.0);   // only the sky around the sun shines through
		}
		light *= PP.A.w;
		p += delta;
	}
	oColor = vec4(PP.B.rgb * (sum / float(n)), 1.0);
}
