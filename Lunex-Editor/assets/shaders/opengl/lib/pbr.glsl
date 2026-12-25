// Surface response shared by the OpenGL lighting stages (deferred/lighting, forward/mesh): GGX, Fresnel,
// Burley diffuse, anisotropy
// ============ CONSTANTS ============
const float PI = 3.14159265359;
const float EPSILON = 0.00001;
const float MIN_DIELECTRIC_F0 = 0.04;
const float MAX_REFLECTION_LOD = 4.0;
const float LIGHT_FALLOFF_BIAS = 0.0001;

// ============ PBR FUNCTIONS ============

float D_GGX(float NdotH, float roughness) {
	float a = roughness * roughness;
	float a2 = a * a;
	float NdotH2 = NdotH * NdotH;
	float nom = a2;
	float denom = (NdotH2 * (a2 - 1.0) + 1.0);
	denom = PI * denom * denom;
	return nom / max(denom, EPSILON);
}

float V_SmithGGXCorrelated(float NdotV, float NdotL, float roughness) {
	float a = roughness * roughness;
	float a2 = a * a;
	float lambdaV = NdotL * sqrt(NdotV * NdotV * (1.0 - a2) + a2);
	float lambdaL = NdotV * sqrt(NdotL * NdotL * (1.0 - a2) + a2);
	return 0.5 / max(lambdaV + lambdaL, EPSILON);
}

// Grazing reflectance: full for any real dielectric / metal, none for surfaces without a specular
// lobe (Diffuse, Emission...), which would otherwise get a bright rim
float F90Of(vec3 F0) { return clamp(dot(F0, vec3(16.5)), 0.0, 1.0); }

vec3 F_Schlick(float cosTheta, vec3 F0) {
	float f = pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
	return F0 + (F90Of(F0) - F0) * f;
}

vec3 F_SchlickRoughness(float cosTheta, vec3 F0, float roughness) {
	return F0 + (max(vec3(1.0 - roughness) * F90Of(F0), F0) - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

// (the cosine of two unit vectors can round to just over 1, and pow of a negative number is not a number)
float Diffuse_Burley(float NdotV, float NdotL, float LdotH, float roughness) {
	float f90 = 0.5 + 2.0 * LdotH * LdotH * roughness;
	float lightScatter = 1.0 + (f90 - 1.0) * pow(clamp(1.0 - NdotL, 0.0, 1.0), 5.0);
	float viewScatter = 1.0 + (f90 - 1.0) * pow(clamp(1.0 - NdotV, 0.0, 1.0), 5.0);
	return lightScatter * viewScatter / PI;
}

float g_Aniso = 0.0;
vec3 g_AnisoTangent = vec3(1.0, 0.0, 0.0);
// Anisotropic GGX (Burley): highlight stretched along T. Returns D * V
float AnisoDV(vec3 N, vec3 V, vec3 L, vec3 H, float NdotV, float NdotL, float NdotH, float roughness, float aniso, vec3 T) {
	vec3 B = cross(N, T);
	float a = roughness * roughness;
	float aspect = sqrt(1.0 - 0.9 * aniso);
	float ax = max(a / aspect, 0.002), ay = max(a * aspect, 0.002);
	float TdotH = dot(T, H), BdotH = dot(B, H);
	float f = TdotH * TdotH / (ax * ax) + BdotH * BdotH / (ay * ay) + NdotH * NdotH;
	float D = 1.0 / (PI * ax * ay * f * f);
	float lv = NdotL * length(vec3(ax * dot(T, V), ay * dot(B, V), NdotV));
	float ll = NdotV * length(vec3(ax * dot(T, L), ay * dot(B, L), NdotL));
	return D * 0.5 / max(lv + ll, 1e-5);
}
// Reflection of the environment: normal bent so that it stretches across the tangent
vec3 AnisoReflect(vec3 N, vec3 V, float roughness, float aniso, vec3 T) {
	vec3 B = cross(N, T);
	vec3 bent = cross(cross(B, V), B);
	float k = aniso * clamp(5.0 * roughness, 0.0, 1.0) * 0.85;
	return reflect(-V, dot(bent, bent) > 1e-6 ? normalize(mix(N, normalize(bent), k)) : N);
}

// Split sum scale and bias of GGX (Karis' analytic fit): reflectance = F0 * x + F90 * y
vec2 EnvBRDFApprox(float roughness, float NdotV) {
	vec4 r = roughness * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
	float a004 = min(r.x * r.x, exp2(-9.28 * NdotV)) * r.x + r.y;
	return max(vec2(-1.04, 1.04) * a004 + r.zw, vec2(0.0));
}
// Multiple scattering (Fdez-Aguera): light a rough surface bounces between its microfacets, which single
// scattering GGX loses (rough metals turn dark). Factor on the specular of the lights
vec3 SpecularEnergy(vec3 F0, float roughness, float NdotV) {
	vec2 ab = EnvBRDFApprox(roughness, NdotV);
	return 1.0 + F0 * (1.0 / max(ab.x + ab.y, 1e-3) - 1.0);
}
// Specular occlusion from the ambient occlusion (Lagarde): creases hide the environment's reflection too
float SpecularOcclusion(float NdotV, float ao, float roughness) {
	return clamp(pow(NdotV + ao, exp2(-16.0 * roughness - 1.0)) - 1.0 + ao, 0.0, 1.0);
}
