// Lights of the OpenGL renderer (SSBO) and their falloff; emissive meshes as box area lights.
// Needs: pbr.glsl
#include "pbr.glsl"

// ============ LIGHTING SYSTEM (SSBO) ============
#define MAX_LIGHTS 10000

struct LightData {
	vec4 Position;
	vec4 Direction;
	vec4 Color;
	vec4 Params;
	vec4 Attenuation;
};

layout(std430, binding = 3) buffer Lights {
	int u_NumLights;
	float _padding3;
	float _padding4;
	float _padding5;
	LightData u_Lights[];
};

// Box area light (emissive meshes). E: irradiance per unit radiance at P (horizon aware); specular through
// the representative point on the box nearest to the reflection ray (GGX widened to the light's size)
struct BoxLight { vec3 L; vec3 Ls; float E; float Spec; float SpecRough; float Size; float Distance; };
BoxLight EvalBoxLight(vec3 P, vec3 N, vec3 V, float roughness, vec3 C, vec3 ax, vec3 ay, float hz, float range) {
	BoxLight b;
	float hx = length(ax), hy = length(ay);
	vec3 ux = ax / hx, uy = ay / hy, uz = cross(ux, uy);
	vec3 d = C - P;
	float d2 = max(dot(d, d), 1e-4);
	float dist = sqrt(d2);
	b.L = d / dist;
	b.Distance = dist;
	// Area of the box seen from P, then its solid angle (saturates to a full hemisphere)
	float A = 4.0 * (hx * hy * abs(dot(b.L, uz)) + hy * hz * abs(dot(b.L, ux)) + hz * hx * abs(dot(b.L, uy)));
	float x = dist / max(range, 1e-3);
	float window = clamp(1.0 - x * x * x * x, 0.0, 1.0);
	window *= window;
	float solid = A / (d2 + A / PI);
	float s = sqrt(clamp(solid / PI, 0.0, 1.0));
	b.Size = sqrt(A / PI);
	b.E = solid * window * pow(clamp((dot(N, b.L) + s) / (1.0 + s), 0.0, 1.0), 1.0 + s);
	vec3 R = reflect(-V, N);
	vec3 q = R * max(dot(d, R), 0.0) - d;
	q = ux * clamp(dot(q, ux), -hx, hx) + uy * clamp(dot(q, uy), -hy, hy) + uz * clamp(dot(q, uz), -hz, hz);
	vec3 ls = d + q;
	float ds = max(length(ls), 1e-3);
	b.Ls = ls / ds;
	float a = roughness * roughness;
	float aw = clamp(a + b.Size / (2.0 * ds), 1e-3, 1.0);
	b.Spec = solid * window * (a / aw) * (a / aw);
	b.SpecRough = roughness;
	return b;
}

// ============ ATTENUATION ============

float GetPhysicalAttenuation(float distance, float range) {
	if (range <= 0.0) return 1.0;
	float attenuation = 1.0 / max(distance * distance + LIGHT_FALLOFF_BIAS, EPSILON);
	float distRatio = min(distance / range, 1.0);
	float window = pow(max(1.0 - pow(distRatio, 4.0), 0.0), 2.0);
	return attenuation * window;
}

float GetSpotAttenuation(vec3 L, vec3 spotDir, float innerCone, float outerCone) {
	float cosAngle = dot(-L, spotDir);
	float epsilon_val = max(innerCone - outerCone, EPSILON);
	float intensity = clamp((cosAngle - outerCone) / epsilon_val, 0.0, 1.0);
	return intensity * intensity * (3.0 - 2.0 * intensity);
}

vec3 GetLightIntensity(vec3 color, float intensity, float distance, float radius) {
	float energyScale = 1.0 / max(radius * radius, 1.0);
	return color * intensity * energyScale;
}

float GetSoftShadow(vec3 L, float NdotL, float lightRadius) {
	float softness = lightRadius * (1.0 - NdotL);
	return smoothstep(-softness, softness, NdotL);
}
