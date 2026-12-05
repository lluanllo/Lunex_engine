// End of a material made with nodes: main() of the fragment stage

void main() {
	LnxBSDF gm = lnx_evaluate_graph();
#ifndef FORWARD
	if (gm.Alpha < 0.5) discard;
#endif
	float metallic = clamp(gm.Metallic, 0.0, 1.0);
	float transmission = clamp(gm.Transmission, 0.0, 1.0) * (1.0 - metallic);
	vec3 baseColor = max(gm.BaseColor, vec3(0.0));
	vec3 albedo = baseColor * (1.0 - transmission);
	float alpha = clamp(gm.Alpha, 0.0, 1.0);
	vec3 N = normalize(gm.Normal);
	float roughness = max(clamp(gm.Roughness, 0.0, 1.0), 0.045);
	float specular = max(gm.Specular, 0.0);
	float ao = clamp(gm.AO, 0.0, 1.0);
	gSubsurface = gm.Subsurface;
	gCoat = clamp(gm.Coat, 0.0, 1.0); gCoatRough = gm.CoatRoughness; gCoatTint = gm.CoatTint;
	gSheen = clamp(gm.Sheen, 0.0, 1.0); gSheenRough = gm.SheenRoughness; gSheenTint = gm.SheenTint;
	gAniso = clamp(gm.Anisotropy, 0.0, 1.0); gTangent = lnx_aniso_tangent(gm.Tangent, N, 0.0);

	vec3 V = ViewDir(vPos);
	vec3 F0 = mix(vec3(0.08 * specular) * gm.SpecularTint, baseColor, metallic);
	vec3 color = Shade(vPos, N, V, albedo, F0, metallic, roughness, ao) + max(gm.Emission, vec3(0.0));
#ifdef FORWARD
	// Transmission: the opaque scene seen through the surface (refracted), blurred by roughness
	if (transmission > 0.0) {
		vec3 dir = gm.Refract > 0.5 ? refract(-V, N, 1.0 / max(gm.IOR, 1.0001)) : -V;
		if (dot(dir, dir) < 1e-6) dir = reflect(-V, N);
		vec3 Fv = F_Schlick(max(dot(N, V), 0.0), F0);
		vec4 clip = F.ViewProj * vec4(vPos + dir * 0.35, 1.0);
		vec2 uv = clamp(clip.xy / max(clip.w, 1e-4) * 0.5 + 0.5, vec2(0.001), vec2(0.999));
		// Previews have no backdrop to refract: the environment instead (like the GL previews)
		vec3 behind = F.Counts.y != 0 ? Env(dir, roughness * F.EnvParams.w) : textureLod(uSceneColor, uv, roughness * 6.0).rgb;
		color += behind * baseColor * transmission * (1.0 - Fv);
	}
	oColor = vec4(color * alpha, alpha);   // premultiplied (blend ONE, ONE_MINUS_SRC_ALPHA)
#else
	oColor = vec4(color, LightFraction(max(gm.Emission, vec3(0.0)), color));
	WriteSurface(N, V, F0, roughness, albedo, metallic);
#endif
	oEntity = P.Entity;
}
