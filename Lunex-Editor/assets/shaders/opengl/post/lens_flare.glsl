#version 450 core

/**
 * PostProcess - Lens Flare
 *
 * Ghosts, halo ring and anamorphic streak of the (downsampled) bloom image.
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

layout(binding = 0) uniform sampler2D u_Source;

layout(std140, binding = 0) uniform FlareParams {
	vec4 u_Flare;      // ghosts, halo radius, distortion, streaks
	vec4 u_Screen;     // aspect
};

vec3 Fetch(vec2 uv, vec2 dir, float amount) {
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return vec3(0.0);
	return min(vec3(texture(u_Source, uv + dir * amount).r, texture(u_Source, uv).g, texture(u_Source, uv - dir * amount).b), vec3(6.0));
}

void main() {
	vec2 uv = v_TexCoords;
	vec2 flip = 1.0 - uv;
	vec2 toCenter = vec2(0.5) - flip;
	vec2 dir = length(toCenter) > 1e-4 ? normalize(toCenter) : vec2(0.0);
	float amount = 0.006 * u_Flare.z;
	vec3 sum = vec3(0.0);
	int ghosts = int(u_Flare.x);
	const vec3 tint[4] = vec3[](vec3(1.0, 0.75, 0.5), vec3(0.6, 0.85, 1.0), vec3(0.8, 1.0, 0.7), vec3(1.0, 0.7, 0.95));
	for (int i = 0; i < ghosts; i++) {
		vec2 g = flip + toCenter * (0.35 * float(i) + (i > 1 ? 0.2 : 0.0));
		float w = pow(clamp(1.0 - length(g - 0.5) / 0.7, 0.0, 1.0), 3.0);
		sum += Fetch(g, dir, amount) * w * tint[i & 3] * 0.12;
	}
	// Halo ring around the image center
	vec2 hd = vec2(toCenter.x * u_Screen.x, toCenter.y);
	hd = length(hd) > 1e-4 ? normalize(hd) : vec2(0.0);
	vec2 h = flip + vec2(hd.x / u_Screen.x, hd.y) * u_Flare.y;
	sum += Fetch(h, dir, amount * 1.5) * pow(clamp(1.0 - length(h - 0.5) / 0.6, 0.0, 1.0), 3.0) * 0.15;
	// Anamorphic streak
	if (u_Flare.w > 0.0) {
		vec3 streak = vec3(0.0);
		float total = 0.0;
		for (int i = -20; i <= 20; i++) {
			float x = float(i) / 20.0;
			float w = exp(-abs(x) * 3.0);
			streak += texture(u_Source, uv + vec2(x * abs(x) * 0.35, 0.0)).rgb * w;
			total += w;
		}
		sum += streak / total * vec3(0.55, 0.7, 1.0) * u_Flare.w * 1.6;
	}
	FragColor = vec4(min(sum, vec3(64.0)), 1.0);
}

#endif
