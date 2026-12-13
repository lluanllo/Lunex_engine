// Material graph library: LnxBSDF (what every shader node produces), mixing closures, colour and normal helpers

// ---------------- Lunex material graph library ----------------
struct LnxBSDF {
	vec3 BaseColor; float Metallic; float Roughness; float Specular;
	vec3 Emission; vec3 Normal; float AO; float Alpha; vec4 Subsurface;
	float IOR; float Transmission; float Refract; vec3 SpecularTint;
	float Coat; float CoatRoughness; float CoatIOR; vec3 CoatTint;
	float Sheen; float SheenRoughness; vec3 SheenTint;
	float Anisotropy; vec3 Tangent;
	// Path tracer only (the raster engine approximates them with the fields above)
	float Translucent; vec3 SubsurfaceRadius; vec3 SubsurfaceAlbedo;
	vec3 VolAbsorption; vec3 VolScatter; vec3 VolEmission; float VolG;
};

// What only a ray tracer can answer: constants in the raster engine
#ifndef LNX_RAYTRACING
float lnx_ao(vec3 n, float dist, bool inside, bool local) { return 1.0; }
vec3 lnx_bevel(vec3 n, float radius, int samples) { return n; }
float lnx_wireframe(float size, bool pixels) { return 0.0; }
float lnx_light_path(int i) { return i == 0 ? 1.0 : i == 7 ? length(LNX_POS - LNX_VIEWPOS) : 0.0; }
#endif
#ifndef LNX_CAMERAPOS
#define LNX_CAMERAPOS LNX_VIEWPOS
#endif

LnxBSDF lnx_bsdf_default() {
	LnxBSDF b;
	b.BaseColor = vec3(0.8); b.Metallic = 0.0; b.Roughness = 0.5; b.Specular = 0.5;
	b.Emission = vec3(0.0); b.Normal = LNX_NORMAL; b.AO = 1.0; b.Alpha = 1.0; b.Subsurface = vec4(0.0);
	b.IOR = 1.5; b.Transmission = 0.0; b.Refract = 1.0; b.SpecularTint = vec3(1.0);
	b.Coat = 0.0; b.CoatRoughness = 0.03; b.CoatIOR = 1.5; b.CoatTint = vec3(1.0);
	b.Sheen = 0.0; b.SheenRoughness = 0.5; b.SheenTint = vec3(1.0);
	b.Anisotropy = 0.0; b.Tangent = vec3(1.0, 0.0, 0.0);
	b.Translucent = 0.0; b.SubsurfaceRadius = vec3(0.05, 0.01, 0.005); b.SubsurfaceAlbedo = vec3(0.8);
	b.VolAbsorption = vec3(0.0); b.VolScatter = vec3(0.0); b.VolEmission = vec3(0.0); b.VolG = 0.0;
	return b;
}

// Direction the highlight is stretched along: tangent made perpendicular to N, rotated (0..1 = full turn)
vec3 lnx_aniso_tangent(vec3 t, vec3 n, float rotation) {
	t -= n * dot(n, t);
	if (dot(t, t) < 1e-6) t = abs(n.y) < 0.99 ? cross(n, vec3(0.0, 1.0, 0.0)) : vec3(1.0, 0.0, 0.0);
	t = normalize(t);
	float a = rotation * 6.2831853;
	return t * cos(a) + cross(n, t) * sin(a);
}

LnxBSDF lnx_bsdf_mix(LnxBSDF a, LnxBSDF b, float t) {
	t = clamp(t, 0.0, 1.0);
	LnxBSDF r;
	r.BaseColor = mix(a.BaseColor, b.BaseColor, t);
	r.Metallic = mix(a.Metallic, b.Metallic, t);
	r.Roughness = mix(a.Roughness, b.Roughness, t);
	r.Specular = mix(a.Specular, b.Specular, t);
	r.Emission = mix(a.Emission, b.Emission, t);
	r.Normal = normalize(mix(a.Normal, b.Normal, t));
	r.AO = mix(a.AO, b.AO, t);
	r.Alpha = mix(a.Alpha, b.Alpha, t);
	r.Subsurface = mix(a.Subsurface, b.Subsurface, t);
	r.IOR = mix(a.IOR, b.IOR, t);
	r.Transmission = mix(a.Transmission, b.Transmission, t);
	r.Refract = mix(a.Refract, b.Refract, t);
	r.SpecularTint = mix(a.SpecularTint, b.SpecularTint, t);
	r.Coat = mix(a.Coat, b.Coat, t);
	r.CoatRoughness = mix(a.CoatRoughness, b.CoatRoughness, t);
	r.CoatIOR = mix(a.CoatIOR, b.CoatIOR, t);
	r.CoatTint = mix(a.CoatTint, b.CoatTint, t);
	r.Sheen = mix(a.Sheen, b.Sheen, t);
	r.SheenRoughness = mix(a.SheenRoughness, b.SheenRoughness, t);
	r.SheenTint = mix(a.SheenTint, b.SheenTint, t);
	r.Anisotropy = mix(a.Anisotropy, b.Anisotropy, t);
	r.Tangent = normalize((b.Anisotropy > a.Anisotropy ? b.Tangent : a.Tangent) + vec3(1e-6));
	r.Translucent = mix(a.Translucent, b.Translucent, t);
	r.SubsurfaceRadius = b.Subsurface.a > a.Subsurface.a ? b.SubsurfaceRadius : a.SubsurfaceRadius;
	r.SubsurfaceAlbedo = b.Subsurface.a > a.Subsurface.a ? b.SubsurfaceAlbedo : a.SubsurfaceAlbedo;
	r.VolAbsorption = mix(a.VolAbsorption, b.VolAbsorption, t);
	r.VolScatter = mix(a.VolScatter, b.VolScatter, t);
	r.VolEmission = mix(a.VolEmission, b.VolEmission, t);
	r.VolG = b.VolScatter.x + b.VolScatter.y + b.VolScatter.z > a.VolScatter.x + a.VolScatter.y + a.VolScatter.z ? b.VolG : a.VolG;
	return r;
}

LnxBSDF lnx_bsdf_add(LnxBSDF a, LnxBSDF b) {
	LnxBSDF r = lnx_bsdf_mix(a, b, 0.5);
	r.BaseColor = min(a.BaseColor + b.BaseColor, vec3(1.0));
	r.Emission = a.Emission + b.Emission;
	r.Alpha = max(a.Alpha, b.Alpha);
	r.Coat = min(a.Coat + b.Coat, 1.0);
	r.Sheen = min(a.Sheen + b.Sheen, 1.0);
	r.Transmission = min(a.Transmission + b.Transmission, 1.0);
	r.VolAbsorption = a.VolAbsorption + b.VolAbsorption;
	r.VolScatter = a.VolScatter + b.VolScatter;
	r.VolEmission = a.VolEmission + b.VolEmission;
	return r;
}

// Shader to RGB: lighting of a closure as a color (lnx_light is provided by the shader template)
vec4 lnx_shader_to_rgb(LnxBSDF b) {
	vec3 c = lnx_light(b.BaseColor * (1.0 - b.Transmission), b.Metallic, b.Roughness, b.Specular, normalize(b.Normal), b.AO) + b.Emission;
	return vec4(c, b.Alpha);
}

float lnx_luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
float lnx_avg(vec3 v) { return (v.x + v.y + v.z) / 3.0; }
float lnx_avg(vec2 v) { return (v.x + v.y) * 0.5; }

vec3 lnx_rgb2hsv(vec3 c) {
	vec4 K = vec4(0.0, -1.0 / 3.0, 2.0 / 3.0, -1.0);
	vec4 p = mix(vec4(c.bg, K.wz), vec4(c.gb, K.xy), step(c.b, c.g));
	vec4 q = mix(vec4(p.xyw, c.r), vec4(c.r, p.yzx), step(p.x, c.r));
	float d = q.x - min(q.w, q.y);
	float e = 1.0e-10;
	return vec3(abs(q.z + (q.w - q.y) / (6.0 * d + e)), d / (q.x + e), q.x);
}

vec3 lnx_hsv2rgb(vec3 c) {
	vec4 K = vec4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
	vec3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
	return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
}

vec3 lnx_view_dir() { return normalize(LNX_VIEWPOS - LNX_POS); }

float lnx_fresnel(float ior, vec3 N) {
	float f0 = (ior - 1.0) / (ior + 1.0);
	f0 *= f0;
	float c = clamp(dot(normalize(N), lnx_view_dir()), 0.0, 1.0);
	return f0 + (1.0 - f0) * pow(1.0 - c, 5.0);
}

float lnx_facing(float blend, vec3 N) {
	float d = abs(dot(normalize(N), lnx_view_dir()));
	blend = clamp(blend, 0.0, 0.99999);
	float e = blend < 0.5 ? 2.0 * blend : 0.5 / (1.0 - blend);
	return 1.0 - pow(d, e);
}

vec3 lnx_normal_map(vec4 color, float strength) {
	vec3 n = color.rgb * 2.0 - 1.0;
	n.xy *= strength;
	return normalize(LNX_TBN * normalize(n));
}

vec3 lnx_bump(float strength, float dist, float h, vec3 N, bool invert) {
	vec3 P = LNX_POS;
	vec3 dpdx = dFdx(P), dpdy = dFdy(P);
	float dhdx = dFdx(h), dhdy = dFdy(h);
	vec3 r1 = cross(dpdy, N), r2 = cross(N, dpdx);
	float det = dot(dpdx, r1);
	vec3 grad = sign(det) * (dhdx * r1 + dhdy * r2);
	float d = invert ? -dist : dist;
	vec3 bumped = normalize(abs(det) * N - d * grad);
	return normalize(mix(N, bumped, clamp(strength, 0.0, 1.0)));
}

mat3 lnx_euler(vec3 r) {
	float cx = cos(r.x), sx = sin(r.x), cy = cos(r.y), sy = sin(r.y), cz = cos(r.z), sz = sin(r.z);
	mat3 Rx = mat3(1.0, 0.0, 0.0, 0.0, cx, sx, 0.0, -sx, cx);
	mat3 Ry = mat3(cy, 0.0, -sy, 0.0, 1.0, 0.0, sy, 0.0, cy);
	mat3 Rz = mat3(cz, sz, 0.0, -sz, cz, 0.0, 0.0, 0.0, 1.0);
	return Rz * Ry * Rx;
}

vec3 lnx_safe_div3(vec3 a, vec3 b) {
	return vec3(b.x != 0.0 ? a.x / b.x : 0.0, b.y != 0.0 ? a.y / b.y : 0.0, b.z != 0.0 ? a.z / b.z : 0.0);
}

vec3 lnx_mapping(vec3 v, vec3 loc, vec3 rot, vec3 sc, int type) {
	mat3 R = lnx_euler(rot);
	if (type == 0) return R * (v * sc) + loc;
	if (type == 1) return lnx_safe_div3(transpose(R) * (v - loc), sc);
	if (type == 2) return R * (v * sc);
	return normalize(R * lnx_safe_div3(v, sc));
}
