// Decals over the surface a ray found: the last thing its closest hit does, so what comes later (the split paths, the
// cache, the caustics, the guides of the denoiser) reads a surface that is painted already. (Called from the ray generation
// it took 8 ms more in a scene of a few decals: the whole state of the path has to be kept around every callable.)
// Needs: header.glsl (payload, gI)
//
// Their boxes are in the scene's structure with a mask of their own: a ray of no length finds those around the point.
// Each one is an instance of no mesh (the last ones of the list, in the order they are painted). In its matrix of the last
// frame: [0] color and opacity, [1] cosines (whole up to x, nothing from y), share of the depth that fades, channels
// (1 color, 2 normal, 4 surface), [2].x not on what moves. Light: the only entity it goes on (-1: any)

layout(location = 2) callableDataEXT EmissionQuery query;
const int DECALS_AT_ONCE = 8;     // over a point: the last ones
const float DECAL_SEEN = 0.35;    // of the length of the ray: the smallest decal a diffuse bounce looks at

// relief: with their bumps, that take three times as long (after a diffuse bounce nobody sees them)
void paintDecals(vec3 o, vec3 d, float cone, bool relief) {
	if (F.VolHeight.w < 0.5) return;
	// In real time a diffuse bounce only takes the colour of what is large from where it left, and the next ones of
	// nothing: scattered rays that run a material each cost more than the picture shows. A still image takes them all
	const bool brief = !relief && F.Accum.z == 0;
	if (brief && ((gRayKind >> 8) & 255u) > 1u) return;
	const float least = brief ? DECAL_SEEN * gRayT : 0.0;
	const vec3 P = o + d * payload.t;
	const int on = gI.Entity;
	const bool moves = gI.Pad > 3.5;
	int found[DECALS_AT_ONCE];
	int count = 0;
	rayQueryEXT q;
	rayQueryInitializeEXT(q, uScene, gl_RayFlagsNoneEXT, MASK_DECAL, P, 0.0, vec3(0.0, 1.0, 0.0), 1e-4);
	while (rayQueryProceedEXT(q)) {
		if (rayQueryGetIntersectionTypeEXT(q, false) != gl_RayQueryCandidateIntersectionAABBEXT) continue;
		const int decal = rayQueryGetIntersectionInstanceCustomIndexEXT(q, false);
		const int only = I[decal].Light;
		if ((only >= 0 && only != on) || (moves && I[decal].PrevModel[2].x > 0.5)) continue;
		if (max(length(I[decal].Model[0].xyz), length(I[decal].Model[2].xyz)) < least) continue;
		if (any(greaterThan(abs((I[decal].ModelInv * vec4(P, 1.0)).xyz), vec3(0.5)))) continue;
		int at = count;
		if (count == DECALS_AT_ONCE) {
			if (decal < found[0]) continue;
			for (at = 0; at < DECALS_AT_ONCE - 1 && found[at + 1] < decal; at++) found[at] = found[at + 1];
		}
		else {
			for (; at > 0 && found[at - 1] > decal; at--) found[at] = found[at - 1];
			count++;
		}
		found[at] = decal;
	}
	if (count == 0) return;

	const vec3 Ng = unpackDir(payload.d[18]);
	vec3 N = unpackDir(payload.d[17]);
	vec2 h = unpackHalf2x16(payload.d[1]);
	vec4 base = vec4(unpackHalf2x16(payload.d[0]), h);   // a: metallic
	vec2 rough = unpackHalf2x16(payload.d[2]);           // y: specular
	h = unpackHalf2x16(payload.d[4]);
	vec4 emission = vec4(unpackHalf2x16(payload.d[3]), h);
	float left = 1.0;                                    // of what is under the paint
	for (int i = 0; i < count; i++) {
		const mat4 look = I[found[i]].PrevModel;
		const vec3 up = normalize(I[found[i]].Model[1].xyz);
		const float height = (I[found[i]].ModelInv * vec4(P, 1.0)).y;
		float a = look[0].a * smoothstep(look[1].y, max(look[1].x, look[1].y + 1e-3), dot(Ng, up))
			* clamp((0.5 - abs(height)) / max(0.5 * look[1].z, 1e-4), 0.0, 1.0);
		if (a < 0.002) continue;
		query.value = P;
		query.from = o;
		query.bary = octEncode(N);
		query.cone = cone;
		query.inst = found[i];
		query.prim = relief && (int(look[1].w) & 2) != 0 ? -1 : -2;
		executeCallableEXT(I[found[i]].Group, 2);
		a = clamp(query.cone * a, 0.0, 1.0);
		if (a < 0.002) continue;
		const int channels = int(look[1].w);
		const vec2 metalRough = unpackUnorm2x16(uint(query.prim));
		if ((channels & 1) != 0) {
			base = mix(base, vec4(clamp(query.value * look[0].rgb, 0.0, 1.0), metalRough.x), a);
			emission.rgb = mix(emission.rgb, query.from, a);
			left *= 1.0 - a;
		}
		if ((channels & 2) != 0) {
			const vec3 bent = mix(N, octDecode(query.bary), a);
			N = dot(bent, bent) > 1e-6 ? normalize(bent) : N;
		}
		if ((channels & 4) != 0) rough.x = mix(rough.x, metalRough.y, a);
	}
	payload.d[0] = packHalf2x16(base.rg);
	payload.d[1] = packHalf2x16(base.ba);
	payload.d[2] = packHalf2x16(rough);
	payload.d[3] = packHalf2x16(emission.rg);
	payload.d[4] = packHalf2x16(emission.ba);
	payload.d[17] = packDir(N);
	if (left < 1.0) {
		// Paint over glass, skin, varnish or velvet: what is under it stays under it
		h = unpackHalf2x16(payload.d[8]);  payload.d[8] = packHalf2x16(vec2(h.x, h.y * left));     // subsurface
		h = unpackHalf2x16(payload.d[10]); payload.d[10] = packHalf2x16(vec2(h.x, h.y * left));   // translucent
		h = unpackHalf2x16(payload.d[11]); payload.d[11] = packHalf2x16(vec2(h.x, h.y * left));   // transmission
		h = unpackHalf2x16(payload.d[12]); payload.d[12] = packHalf2x16(vec2(h.x, h.y * left));   // coat
		vec4 sheen = unpackUnorm4x8(payload.d[14]); sheen.a *= left; payload.d[14] = packUnorm4x8(sheen);
	}
}
