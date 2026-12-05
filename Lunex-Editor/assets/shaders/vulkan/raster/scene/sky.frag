// Fragment: the sky (HDRI) behind the scene

#include "../lib/common.glsl"

layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;
layout(location = 1) out int oEntity;
layout(location = 2) out vec4 oNormalRough;
layout(location = 3) out vec4 oSpecular;
layout(location = 4) out vec4 oAlbedo;
void main() {
	oNormalRough = vec4(0.0);
	oSpecular = vec4(0.0);
	oAlbedo = vec4(0.0);
	vec4 a = F.InvViewProj * vec4(vNDC, -1.0, 1.0);
	vec4 b = F.InvViewProj * vec4(vNDC, 1.0, 1.0);
	vec3 d = normalize(b.xyz / b.w - a.xyz / a.w);
	vec3 c;
	if (F.EnvParams.z > 0.5) {
		float cr = cos(F.EnvParams.y), sr = sin(F.EnvParams.y);
		vec3 r = vec3(cr * d.x - sr * d.z, d.y, sr * d.x + cr * d.z);
		vec2 uv = vec2(atan(r.z, r.x) / (2.0 * PI) + 0.5, acos(clamp(r.y, -1.0, 1.0)) / PI);
		c = textureLod(uEnv, uv, 0.0).rgb * F.EnvParams.x;
	}
	else c = mix(vec3(0.25, 0.22, 0.2), vec3(0.45, 0.6, 0.85), clamp(d.y * 0.5 + 0.5, 0.0, 1.0));
	// Only the bright parts of the sky (the sun) are light sources for the bloom
	oColor = vec4(c, smoothstep(6.0, 16.0, max(c.r, max(c.g, c.b))));
	oEntity = -1;
}
