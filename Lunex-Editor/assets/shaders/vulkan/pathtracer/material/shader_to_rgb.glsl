// Material graph
// Shader to RGB: direct light (shadow rays) and environment on one surface
// Needs: graph_inputs.glsl (included before by the stage)

float lnxShadow(vec3 p, vec3 n, vec3 d, float tmax) {
#ifdef STAGE_CHIT
	if (gPass != 2) return 1.0;
	rayQueryEXT q;
	rayQueryInitializeEXT(q, uScene, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, MASK_RADIANCE, offsetRay(p, n), 0.0, d, tmax);
	rayQueryProceedEXT(q);
	return rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;
#else
	return 1.0;
#endif
}
vec3 lnx_light(vec3 albedo, float metallic, float roughness, float specular, vec3 N, float ao) {
	vec3 V = -gRayD, P = gPos;
	roughness = max(roughness, 0.045);
	float a2 = roughness * roughness * roughness * roughness;
	vec3 F0 = mix(vec3(0.08 * specular), albedo, metallic);
	float f90 = clamp(dot(F0, vec3(16.5)), 0.0, 1.0);
	float NdotV = max(dot(N, V), 1e-4);
	vec3 Lo = vec3(0.0);
	for (int i = 0; i < F.Counts.z; i++) {
		Light l = L[i];
		int type = int(l.DirType.w);
		vec3 Ld;
		float att = 1.0, tmax = 1e6;
		if (type == 0) Ld = normalize(-l.DirType.xyz);
		else {
			vec3 d = l.PosRange.xyz - P;
			float dist = length(d), range = max(l.PosRange.w, 1e-3), x = dist / range;
			Ld = d / max(dist, 1e-4);
			if (x >= 1.0) continue;
			float window = clamp(1.0 - x * x * x * x, 0.0, 1.0);
			window *= window;
			if (type == 3) {
				float hx = length(l.DirType.xyz), hy = length(l.Axis.xyz), hz = l.Cone.x;
				float A = 4.0 * (hx * hy + hy * hz + hz * hx) / 1.5;
				att = A / (dist * dist + A / PI) * window;
				tmax = max(dist - max(hx, max(hy, hz)) * 1.8, 0.0);
			}
			else {
				att = window / (dist * dist + 1e-4) / max(range * range * 0.01, 1.0);
				tmax = max(dist - max(l.Axis.w, 1e-3), 0.0);
			}
			if (type == 2) {
				float k = clamp((dot(-Ld, normalize(l.DirType.xyz)) - l.Cone.y) / max(l.Cone.x - l.Cone.y, 1e-4), 0.0, 1.0);
				att *= k * k * (3.0 - 2.0 * k);
			}
		}
		float NdotL = dot(N, Ld);
		if (att <= 0.0 || NdotL <= 0.0) continue;
		vec3 H = normalize(V + Ld);
		float NdotH = max(dot(N, H), 0.0), dn = NdotH * NdotH * (a2 - 1.0) + 1.0;
		float vis = 0.5 / max(NdotL * sqrt(NdotV * NdotV * (1.0 - a2) + a2) + NdotV * sqrt(NdotL * NdotL * (1.0 - a2) + a2), 1e-5);
		vec3 Fs = F0 + (f90 - F0) * pow(1.0 - clamp(dot(V, H), 0.0, 1.0), 5.0);
		vec3 f = (1.0 - Fs) * (1.0 - metallic) * albedo / PI + Fs * (a2 / (PI * dn * dn) * vis);
		float s = l.Cone.w > 0.5 ? 1.0 : lnxShadow(P, gFront ? normalize(gNg) : -normalize(gNg), Ld, tmax);
		Lo += f * l.Color.rgb * l.Color.w * att * NdotL * s;
	}
	vec3 Fa = F0 + (max(vec3(1.0 - roughness), F0) * f90 - F0 * f90) * pow(clamp(1.0 - NdotV, 0.0, 1.0), 5.0);
	vec3 amb = envSeen(N, max(F.Env.w - 1.0, 0.0)) * albedo * (1.0 - Fa) * (1.0 - metallic) + envSeen(reflect(-V, N), roughness * F.Env.w) * Fa;
	return Lo + amb * F.EnvDist.w * ao;
}
