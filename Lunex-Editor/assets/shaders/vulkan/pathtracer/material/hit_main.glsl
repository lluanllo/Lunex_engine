// main() of every material hit stage: evaluates the LnxBSDF and packs it in the payload
// Needs: a material body (graph or classic) (included before by the stage)

#undef dFdx
#undef dFdy
#undef fwidth
float finite(float v) { return isnan(v) || isinf(v) ? 0.0 : v; }
vec3 finite(vec3 v) { return vec3(finite(v.x), finite(v.y), finite(v.z)); }

void lnxBegin(int inst, int prim, vec2 bary, vec3 o, vec3 d, float t, uint kind, float cone) {
	gRayO = o; gRayD = d; gRayT = t; gRayKind = kind; gCone = cone;
	lnxSetup(inst, prim);
	// Emitters that light sampling picks: bounce rays read their textures at the footprint of the
	// light queries (lights.glsl, cone 0.01), not at the path's own cone. The two estimates are
	// weighed together by MIS, so they must see the same emission: with the wide cone of a diffuse
	// bounce, the blurred mips lit the dark parts of an emission image that light sampling saw
	// dark, and that light was counted twice (+13% on an image checker panel).
	if (gI.Light >= 0 && (kind & (RAY_CAMERA | RAY_SHADOW)) == 0u) gCone = 0.01;
	gFront = dot(gNg, d) < 0.0;
#if !defined(STAGE_CHIT) && !defined(STAGE_AHIT)
	gFragCoord = vec4((vec2(gl_LaunchIDEXT.xy) + 0.5) / F.Jitter.w, 0.5, 1.0);
#else
	gFragCoord = vec4((vec2(payload.bary & 0xFFFFu, payload.bary >> 16) + 0.5) / F.Jitter.w, 0.5, 1.0);
#endif
	lnxInterpolate(bary);
}

#if defined(STAGE_CHIT)
#include "decals.glsl"
void main() {
#ifdef PT_CLOCK
	uint t0 = TNOW();
#endif
	float cone = uintBitsToFloat(payload.d[1]) + uintBitsToFloat(payload.d[2]) * gl_HitTEXT;
	gSeed = payload.d[3];
	lnxBegin(gl_InstanceCustomIndexEXT, gl_PrimitiveID, attribs, gl_WorldRayOriginEXT, gl_WorldRayDirectionEXT, gl_HitTEXT, payload.d[0], cone);
	vec2 dx, dy;
	lnxFootprint(dx, dy);
#ifdef DERIVATIVES
	float lod = gLod;
	gPass = 0; gSlot = 0; lnxInterpolate(attribs + dx); lnx_evaluate_graph();
	gPass = 1; gSlot = 0; gLod = lod; lnxInterpolate(attribs + dy); lnx_evaluate_graph();
	gPass = 2; gSlot = 0; gLod = lod; lnxInterpolate(attribs);
#endif
	LnxBSDF b = lnx_evaluate_graph();
	vec3 Ng = normalize(gFront ? gNg : -gNg);
	vec3 N = finite(b.Normal);
	N = dot(N, N) > 1e-8 ? normalize(N) : gNormal;
	// (without anisotropy any tangent will do: the vertices do not have to load theirs)
	vec3 tangent = b.Anisotropy > 0.0 ? finite(b.Tangent) : vec3(1.0, 0.0, 0.0);
	tangent = dot(tangent, tangent) > 1e-8 ? normalize(tangent) : vec3(1.0, 0.0, 0.0);
	vec3 base = max(finite(b.BaseColor), vec3(0.0)), emission = clamp(finite(b.Emission), vec3(0.0), vec3(60000.0));
	payload.t = gl_HitTEXT;
	payload.inst = gl_InstanceCustomIndexEXT;
	payload.prim = gl_PrimitiveID;
	payload.bary = packUnorm2x16(attribs);
	payload.d[0] = packHalf2x16(base.rg);
	payload.d[1] = packHalf2x16(vec2(base.b, clamp(b.Metallic, 0.0, 1.0)));
	payload.d[2] = packHalf2x16(vec2(clamp(b.Roughness, 0.0, 1.0), max(b.Specular, 0.0)));
	payload.d[3] = packHalf2x16(emission.rg);
	payload.d[4] = packHalf2x16(vec2(emission.b, gFront ? 1.0 : 0.0));
	payload.d[5] = packHalf2x16(b.SpecularTint.rg);
	payload.d[6] = packHalf2x16(vec2(b.SpecularTint.b, clamp(b.Anisotropy, 0.0, 1.0)));
	payload.d[7] = packHalf2x16(b.SubsurfaceAlbedo.rg);
	payload.d[8] = packHalf2x16(vec2(b.SubsurfaceAlbedo.b, clamp(b.Subsurface.a - b.Translucent, 0.0, 1.0)));   // (a translucent sheet has no inside: its light goes through)
	payload.d[9] = packHalf2x16(b.SubsurfaceRadius.rg);
	payload.d[10] = packHalf2x16(vec2(b.SubsurfaceRadius.b, clamp(b.Translucent, 0.0, 1.0)));
	payload.d[11] = packHalf2x16(vec2(max(b.IOR, 1.0), clamp(b.Transmission, 0.0, 1.0)));
	payload.d[12] = packHalf2x16(vec2(b.Refract, clamp(b.Coat, 0.0, 1.0)));
	payload.d[13] = packHalf2x16(vec2(b.CoatRoughness, b.CoatIOR));
	payload.d[14] = packUnorm4x8(vec4(clamp(b.CoatTint, 0.0, 1.0), clamp(b.Sheen, 0.0, 1.0)));
	payload.d[15] = packHalf2x16(vec2(b.SheenRoughness, b.SheenTint.r));
	payload.d[16] = packHalf2x16(b.SheenTint.gb);
	payload.d[17] = packDir(N);
	payload.d[18] = packDir(Ng);
	payload.d[19] = packDir(tangent);
	payload.d[20] = packHalf2x16(b.VolAbsorption.rg);
	payload.d[21] = packHalf2x16(vec2(b.VolAbsorption.b, b.VolScatter.r));
	payload.d[22] = packHalf2x16(b.VolScatter.gb);
	payload.d[23] = packHalf2x16(b.VolEmission.rg);
	payload.d[24] = packHalf2x16(vec2(b.VolEmission.b, b.VolG));
	payload.d[25] = packDir(gNormal);
	paintDecals(gRayO, gRayD, cone, (gRayKind & RAY_DIFFUSE) == 0u);
#ifdef PT_CLOCK
	payload.d[26] = TNOW() - t0;
#endif
}
#elif defined(STAGE_AHIT)
void main() {
	gSeed = hashCombine(payload.d[3], uint(gl_PrimitiveID) * 31u + floatBitsToUint(gl_HitTEXT));
	gPass = 1;
	lnxBegin(gl_InstanceCustomIndexEXT, gl_PrimitiveID, attribs, gl_WorldRayOriginEXT, gl_WorldRayDirectionEXT, gl_HitTEXT, payload.d[0],
		uintBitsToFloat(payload.d[1]) + uintBitsToFloat(payload.d[2]) * gl_HitTEXT);
	vec2 dx, dy;
	lnxFootprint(dx, dy);
	LnxBSDF b = lnx_evaluate_graph();
#ifdef BLENDED
	if (b.Alpha < 0.999 && gRandom() >= b.Alpha) ignoreIntersectionEXT;
#else
	if (b.Alpha < 0.5) ignoreIntersectionEXT;
#endif
}
#elif defined(STAGE_SHADOW)
void main() {
#ifdef PT_CLOCK
	uint t0 = TNOW();
#endif
	gSeed = hashCombine(shadow.seed, uint(gl_PrimitiveID));
	gPass = 1;
	lnxBegin(gl_InstanceCustomIndexEXT, gl_PrimitiveID, attribs, gl_WorldRayOriginEXT, gl_WorldRayDirectionEXT, gl_HitTEXT, RAY_SHADOW, 0.002 * gl_HitTEXT);
	vec2 dx, dy;
	lnxFootprint(dx, dy);
	LnxBSDF b = lnx_evaluate_graph();
	float alpha = clamp(b.Alpha, 0.0, 1.0);
#ifndef BLENDED
	alpha = alpha < 0.5 ? 0.0 : 1.0;
#endif
	float trans = clamp(b.Transmission, 0.0, 1.0) * (1.0 - clamp(b.Metallic, 0.0, 1.0));
	// Glass: tinted shadow without refraction. (Off: only straight-through surfaces let light pass)
	if (b.Refract > 0.5) {
		// (its caustics arrive as photons)
		if ((F.Quality.z & FLAG_TINTED_SHADOWS) == 0 || mod(gI.Pad, 4.0) > 1.5) trans = 0.0;
		float f0 = min(0.08 * max(b.Specular, 0.0), 1.0);
		trans *= 1.0 - (f0 + (1.0 - f0) * pow(1.0 - min(abs(dot(normalize(b.Normal), gRayD)), 1.0), 5.0));
	}
	shadow.T *= mix(vec3(1.0), clamp(b.BaseColor, 0.0, 1.0) * trans, alpha);
#ifdef PT_CLOCK
	shadow.ticks += TNOW() - t0;
#endif
	if (max3(shadow.T) > 0.004) ignoreIntersectionEXT;
}
#elif defined(STAGE_CALL)
#ifdef DECAL
// The material of a decal on a surface that is not its own (decals.glsl).
// In: value the point, from where it is seen from, bary the normal there, cone the width of the ray.
// Out: value color, from emission, bary the new normal, cone alpha, prim metallic and roughness
void lnxDecalAt(vec3 p) {
	gPos = p;
	vec3 local = (gI.ModelInv * vec4(p, 1.0)).xyz;
	gUV = gUV1 = vec2(local.x + 0.5, 0.5 - local.z);
}
void lnxDecal() {
	gInst = query.inst;
	gI = I[gInst];
	const vec3 P = query.value;
	gCone = query.cone; gRayKind = RAY_DIFFUSE; gRayO = query.from;
	gRayT = max(distance(P, query.from), 1e-6);
	gRayD = (P - query.from) / gRayT;
	gFront = true;
	gFragCoord = vec4(0.5);
	gColor = vec4(1.0);
	gNormal = octDecode(query.bary);
	gNg = gNormal;
	const vec3 side = gI.Model[0].xyz, up = -gI.Model[2].xyz;
	vec3 t = normalize(side - gNormal * dot(side, gNormal) + 1e-6), b = cross(gNormal, t);
	gTBN = mat3(t, dot(b, up) < 0.0 ? -b : b, gNormal);
	const float facing = dot(gNormal, gRayD), slope = abs(facing) < 0.05 ? (facing < 0.0 ? -0.05 : 0.05) : facing;
	const float lod = log2(max(gCone / sqrt(max(abs(facing), 0.05)), 1e-9)) - 0.5 * log2(max(length(side) * length(up), 1e-12));
	gLod = lod;
#ifdef DERIVATIVES
	vec3 ax, ay;
	basis(gRayD, ax, ay);
	const bool relief = query.prim == -1;
	if (relief) {
		gPass = 0; gSlot = 0; lnxDecalAt(P + (ax - gRayD * (dot(ax, gNormal) / slope)) * gCone);
		// (most of a decal is empty: known a pixel away)
		if (!(lnx_evaluate_graph().Alpha > 0.0)) { query.cone = 0.0; return; }
		gPass = 1; gSlot = 0; gLod = lod; lnxDecalAt(P + (ay - gRayD * (dot(ay, gNormal) / slope)) * gCone); lnx_evaluate_graph();
		gSlot = 0; gLod = lod;
	}
	gPass = relief ? 2 : 1;   // (1: every difference is 0)
#else
	gPass = 2;
#endif
	lnxDecalAt(P);
	LnxBSDF s = lnx_evaluate_graph();
	vec3 N = finite(s.Normal);
	query.value = max(finite(s.BaseColor), vec3(0.0));
	query.from = clamp(finite(s.Emission), vec3(0.0), vec3(60000.0));
	query.bary = octEncode(dot(N, N) > 1e-8 ? normalize(N) : gNormal);
	query.cone = clamp(finite(s.Alpha), 0.0, 1.0);
	query.prim = int(packUnorm2x16(clamp(vec2(finite(s.Metallic), finite(s.Roughness)), 0.0, 1.0)));
}
#endif
void main() {
#ifdef DECAL
	if (query.prim < 0) { lnxDecal(); return; }
#endif
	gSeed = 1u;
	gPass = 1;
	vec3 w = vec3(1.0 - query.bary.x - query.bary.y, query.bary);
	gCone = query.cone; gRayKind = RAY_DIFFUSE; gRayO = query.from;
	lnxSetup(query.inst, query.prim);
	vec3 p = gP[0] * w.x + gP[1] * w.y + gP[2] * w.z;
	gRayT = distance(p, query.from);
	gRayD = (p - query.from) / max(gRayT, 1e-6);
	gFront = dot(gNg, gRayD) < 0.0;
	gFragCoord = vec4(0.5);
	lnxInterpolate(query.bary);
	vec2 dx, dy;
	lnxFootprint(dx, dy);
	LnxBSDF b = lnx_evaluate_graph();
	query.value = clamp(finite(b.Emission), vec3(0.0), vec3(60000.0));
	query.from = vec3(b.Alpha);
}
#endif
