// What the code generated from a material graph expects from a fragment shader
// What the generated code expects from a fragment shader
// Needs: header.glsl (included before by the stage)

#define LNX_RAYTRACING
#define LNX_UV gUV
#define LNX_UV1 gUV1
#define LNX_COLOR gColor
#define LNX_POS gPos
#define LNX_NORMAL gNormal
#define LNX_TBN gTBN
#define LNX_VIEWPOS gRayO
#define LNX_CAMERAPOS F.CamPos.xyz
#define LNX_VIEW F.View
#define LNX_VIEWPROJ F.ViewProj
#define LNX_MODEL gI.Model
#define LNX_MODEL_INV gI.ModelInv
#define LNX_OBJECT_ID float(gI.Entity)
#ifdef DECAL
#define LNX_OBJPOS vec3(gUV - 0.5, (gI.ModelInv * vec4(gPos, 1.0)).y)   // (as in the raster: flat over its image)
#else
#define LNX_OBJPOS (gI.ModelInv * vec4(gPos, 1.0)).xyz
#endif
#define u_GraphParams gI.Params.v

// Screen derivatives: the graph runs shifted one pixel in x and in y, then at the point itself
vec4 gDeriv[24];
int lnxSlot() { int s = min(gSlot, 23); gSlot++; return s; }
vec4 lnxDerivative(vec4 v, int axis) {
	int s = lnxSlot();
	if (gPass == axis) { gDeriv[s] = v; return vec4(0.0); }
	return gPass == 2 ? gDeriv[s] - v : vec4(0.0);
}
float lnxDx(float v) { return lnxDerivative(vec4(v), 0).x; }
vec2 lnxDx(vec2 v) { return lnxDerivative(vec4(v, 0.0, 0.0), 0).xy; }
vec3 lnxDx(vec3 v) { return lnxDerivative(vec4(v, 0.0), 0).xyz; }
vec4 lnxDx(vec4 v) { return lnxDerivative(v, 0); }
float lnxDy(float v) { return lnxDerivative(vec4(v), 1).x; }
vec2 lnxDy(vec2 v) { return lnxDerivative(vec4(v, 0.0, 0.0), 1).xy; }
vec3 lnxDy(vec3 v) { return lnxDerivative(vec4(v, 0.0), 1).xyz; }
vec4 lnxDy(vec4 v) { return lnxDerivative(v, 1); }
float lnxFw(float v) { return abs(lnxDx(v)) + abs(lnxDy(v)); }
vec2 lnxFw(vec2 v) { return abs(lnxDx(v)) + abs(lnxDy(v)); }
vec3 lnxFw(vec3 v) { return abs(lnxDx(v)) + abs(lnxDy(v)); }
vec4 lnxFw(vec4 v) { return abs(lnxDx(v)) + abs(lnxDy(v)); }
#define dFdx lnxDx
#define dFdy lnxDy
#define fwidth lnxFw
#define dFdxFine lnxDx
#define dFdyFine lnxDy
#define dFdxCoarse lnxDx
#define dFdyCoarse lnxDy
#define fwidthFine lnxFw
#define fwidthCoarse lnxFw

// Textures: samplers are indices of the bindless array
vec4 lnxTexture(uint s, vec2 uv) {
	vec2 size = vec2(textureSize(uTextures[nonuniformEXT(s)], 0));
	return textureLod(uTextures[nonuniformEXT(s)], uv, max(gLod + 0.5 * log2(size.x * size.y), 0.0));
}
vec4 lnxTexture(uint s, vec2 uv, float bias) {
	vec2 size = vec2(textureSize(uTextures[nonuniformEXT(s)], 0));
	return textureLod(uTextures[nonuniformEXT(s)], uv, max(gLod + bias + 0.5 * log2(size.x * size.y), 0.0));
}
vec4 lnxTextureLod(uint s, vec2 uv, float lod) { return textureLod(uTextures[nonuniformEXT(s)], uv, lod); }
vec4 lnxTextureGrad(uint s, vec2 uv, vec2 dx, vec2 dy) { return lnxTexture(s, uv); }
vec4 lnxTexelFetch(uint s, ivec2 p, int lod) { return texelFetch(uTextures[nonuniformEXT(s)], p, lod); }
ivec2 lnxTextureSize(uint s, int lod) { return textureSize(uTextures[nonuniformEXT(s)], lod); }

// Any instance: position, normal of a ray query hit
void lnxQueryHit(int inst, int prim, vec2 b, out vec3 p, out vec3 n) {
	Instance o = I[inst];
	uvec3 idx = o.Indices.i[prim];
	vec3 w = vec3(1.0 - b.x - b.y, b);
	Vertex v0 = o.Vertices.v[idx.x], v1 = o.Vertices.v[idx.y], v2 = o.Vertices.v[idx.z];
	p = (o.Model * vec4(v0.P * w.x + v1.P * w.y + v2.P * w.z, 1.0)).xyz;
	n = transpose(mat3(o.ModelInv)) * (NormalOf(v0) * w.x + NormalOf(v1) * w.y + NormalOf(v2) * w.z);
	n /= max(length(n), 1e-12);
}

// Ambient Occlusion node: white where nothing is within `dist`
float lnx_ao(vec3 n, float dist, bool inside, bool local) {
#ifdef STAGE_CHIT
	if (gPass != 2) return 1.0;
	if (inside) n = -n;
	vec3 t, b;
	basis(n, t, b);
	float open = 0.0;
	for (int i = 0; i < 2; i++) {
		float r = sqrt(gRandom()), a = gRandom() * 2.0 * PI;
		vec3 d = t * (r * cos(a)) + b * (r * sin(a)) + n * sqrt(max(1.0 - r * r, 0.0));
		rayQueryEXT q;
		rayQueryInitializeEXT(q, uScene, gl_RayFlagsNoOpaqueEXT, MASK_RADIANCE, offsetRay(gPos, n), 0.0, d, dist > 0.0 ? dist : 1e6);
		bool hit = false;
		while (rayQueryProceedEXT(q)) {
			if (rayQueryGetIntersectionTypeEXT(q, false) != gl_RayQueryCandidateIntersectionTriangleEXT) continue;
			if (local && rayQueryGetIntersectionInstanceCustomIndexEXT(q, false) != gInst) continue;
			hit = true;
			rayQueryTerminateEXT(q);
		}
		open += hit ? 0.0 : 0.5;
	}
	return open;
#else
	return 1.0;
#endif
}

// Bevel node: normals of the surface around the point, averaged
vec3 lnx_bevel(vec3 n, float radius, int samples) {
#ifdef STAGE_CHIT
	if (gPass != 2 || radius <= 0.0) return n;
	vec3 t, b, sum = vec3(0.0);
	basis(n, t, b);
	int rays = min(samples, 6);
	for (int i = 0; i < rays; i++) {
		// Probe across a disk perpendicular to the normal or one of the tangents (Cycles)
		float pick = gRandom();
		vec3 axis = pick < 0.5 ? n : pick < 0.75 ? t : b;
		vec3 u, v;
		basis(axis, u, v);
		float r = radius * sqrt(gRandom()), a = gRandom() * 2.0 * PI;
		vec3 o = gPos + u * (r * cos(a)) + v * (r * sin(a)) + axis * radius;
		rayQueryEXT q;
		rayQueryInitializeEXT(q, uScene, gl_RayFlagsNoOpaqueEXT, MASK_RADIANCE, o, 0.0, -axis, 2.0 * radius);
		while (rayQueryProceedEXT(q))
			if (rayQueryGetIntersectionTypeEXT(q, false) == gl_RayQueryCandidateIntersectionTriangleEXT && rayQueryGetIntersectionInstanceCustomIndexEXT(q, false) == gInst)
				rayQueryConfirmIntersectionEXT(q);
		if (rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionTriangleEXT) continue;
		vec3 hp, hn;
		lnxQueryHit(rayQueryGetIntersectionInstanceCustomIndexEXT(q, true), rayQueryGetIntersectionPrimitiveIndexEXT(q, true), rayQueryGetIntersectionBarycentricsEXT(q, true), hp, hn);
		if (!gFront) hn = -hn;
		if (distance(hp, gPos) > radius) continue;
		sum += hn * abs(dot(hn, axis));
	}
	return dot(sum, sum) > 1e-8 ? normalize(sum) : n;
#else
	return n;
#endif
}

float lnx_wireframe(float size, bool pixels) {
	float area2 = length(gNg);
	vec2 e0 = vec2(0.0);
	float d = 1e20;
	for (int k = 0; k < 3; k++) {
		vec3 e = gP[(k + 1) % 3] - gP[k];
		d = min(d, length(cross(e, gPos - gP[k])) / max(length(e), 1e-9));
	}
	return d < size * (pixels ? gCone : 1.0) * 0.5 ? 1.0 : 0.0;
}

// Light Path node (outputs in order)
float lnx_light_path(int i) {
	bool yes = false;
	switch (i) {
		case 0: yes = (gRayKind & RAY_CAMERA) != 0u; break;
		case 1: yes = (gRayKind & RAY_SHADOW) != 0u; break;
		case 2: yes = (gRayKind & RAY_DIFFUSE) != 0u; break;
		case 3: yes = (gRayKind & RAY_GLOSSY) != 0u; break;
		case 4: yes = (gRayKind & RAY_SINGULAR) != 0u; break;
		case 5: yes = (gRayKind & RAY_REFLECTION) != 0u; break;
		case 6: yes = (gRayKind & RAY_TRANSMISSION) != 0u; break;
		case 7: return gRayT;
		case 8: return float((gRayKind >> 8) & 255u);
		case 9: return float((gRayKind >> 16) & 15u);
		case 10: return float((gRayKind >> 20) & 15u);
		case 11: return float((gRayKind >> 24) & 15u);
		case 12: return float((gRayKind >> 28) & 15u);
	}
	return yes ? 1.0 : 0.0;
}
