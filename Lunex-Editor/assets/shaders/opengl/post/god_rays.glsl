#version 450 core

/**
 * PostProcess - Light shafts of the sun (GodRaysPass)
 *
 * u_Mode 0 (half resolution): from each pixel toward the sun's place on the screen, the sky seen
 *   along the way (nothing drawn in front, depth = far) adds the sun's light, fainter with each
 *   step and away from the sun.
 * u_Mode 1: 3x3 filter of that image, added onto the scene (additive blending).
 * Same shafts as the Vulkan raster (vulkan/raster/post/god_rays.frag + add_filtered.frag).
 */

#ifdef VERTEX

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec2 a_TexCoords;

layout(location = 0) out vec2 v_TexCoords;

void main() {
	v_TexCoords = a_TexCoords;
	gl_Position = vec4(a_Position, 1.0);
}

#elif defined(FRAGMENT)

layout(location = 0) out vec4 FragColor;
layout(location = 0) in vec2 v_TexCoords;

layout(binding = 0) uniform sampler2D u_Source;   // 0: depth, 1: the shafts

layout(std140, binding = 0) uniform GodRaysParams {
	vec4 u_March;     // sun uv, length of the march (fraction of the way to the sun), decay per sample
	vec4 u_Light;     // sun color x strength, aspect (width / height)
	vec4 u_Texel;     // xy: texel of the shafts image
	int  u_Mode;
	int  u_Samples;
	int  u_Pad0, u_Pad1;
};

float IGN(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }

vec3 March(vec2 uv) {
	int n = clamp(u_Samples, 8, 128);
	vec2 delta = (u_March.xy - uv) * u_March.z / float(n);
	vec2 p = uv + delta * IGN(gl_FragCoord.xy);
	float light = 1.0, sum = 0.0;
	for (int i = 0; i < n; i++) {
		bool inside = all(greaterThanEqual(p, vec2(0.0))) && all(lessThanEqual(p, vec2(1.0)));
		if (inside && textureLod(u_Source, p, 0.0).r >= 1.0) {
			vec2 d = (p - u_March.xy) * vec2(u_Light.w, 1.0);
			sum += light * exp(-dot(d, d) * 40.0);   // only the sky around the sun shines through
		}
		light *= u_March.w;
		p += delta;
	}
	return u_Light.rgb * (sum / float(n));
}

vec3 Filtered(vec2 uv) {
	vec2 t = u_Texel.xy * 1.5;
	vec3 s = vec3(0.0);
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++)
			s += texture(u_Source, uv + vec2(x, y) * t).rgb * ((x == 0 && y == 0) ? 0.25 : 0.09375);
	return s;
}

void main() {
	// Alpha 0 when added: the scene's alpha (the bloom mask) stays
	FragColor = u_Mode == 0 ? vec4(March(v_TexCoords), 1.0) : vec4(Filtered(v_TexCoords), 0.0);
}

#endif
