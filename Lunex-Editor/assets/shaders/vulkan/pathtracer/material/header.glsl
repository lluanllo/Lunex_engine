// Material hit stages: surface reconstruction from the hit (STAGE_CHIT, STAGE_AHIT, STAGE_SHADOW, STAGE_CALL)
// Hit stages of every material, before the generated code
// Needs: common.glsl (included before by the stage)

#if defined(STAGE_CHIT) || defined(STAGE_AHIT)
layout(location = 0) rayPayloadInEXT HitPayload payload;
hitAttributeEXT vec2 attribs;
#elif defined(STAGE_SHADOW)
layout(location = 1) rayPayloadInEXT ShadowPayload shadow;
hitAttributeEXT vec2 attribs;
#elif defined(STAGE_CALL)
layout(location = 0) callableDataInEXT EmissionQuery query;
#endif

int gInst; Instance gI;
vec3 gP[3], gN[3], gT[3], gB[3]; vec2 gUV3[3], gUV13[3]; vec4 gColor3[3];
vec3 gE1, gE2, gNg;                  // triangle edges, geometric normal (outwards)
bool gFront;
vec3 gPos, gNormal; vec2 gUV, gUV1; vec4 gColor; mat3 gTBN;
vec3 gRayO, gRayD; float gRayT, gCone; uint gRayKind, gSeed; vec4 gFragCoord;
float gLod;
int gPass = 2, gSlot = 0;            // derivatives: 0 = shifted in x, 1 = shifted in y, 2 = the point itself
float gRandom() { gSeed = hashU(gSeed + 0x9e3779b9u); return float(gSeed >> 8) / 16777216.0; }

void lnxInterpolate(vec2 b) {
	vec3 w = vec3(1.0 - b.x - b.y, b.x, b.y);
	gPos = gP[0] * w.x + gP[1] * w.y + gP[2] * w.z;
	gUV = gUV3[0] * w.x + gUV3[1] * w.y + gUV3[2] * w.z;
	gUV1 = gUV13[0] * w.x + gUV13[1] * w.y + gUV13[2] * w.z;
	gColor = gColor3[0] * w.x + gColor3[1] * w.y + gColor3[2] * w.z;
	vec3 n = gN[0] * w.x + gN[1] * w.y + gN[2] * w.z;
	n = dot(n, n) > 1e-12 ? normalize(n) : normalize(gNg);
	gNormal = gFront ? n : -n;
	vec3 t = gT[0] * w.x + gT[1] * w.y + gT[2] * w.z, bt = gB[0] * w.x + gB[1] * w.y + gB[2] * w.z;
	gTBN = mat3(dot(t, t) > 1e-12 ? normalize(t) : vec3(1.0, 0.0, 0.0), dot(bt, bt) > 1e-12 ? normalize(bt) : vec3(0.0, 1.0, 0.0), gNormal);
}

void lnxSetup(int inst, int prim) {
	gInst = inst;
	gI = I[inst];
	uvec3 idx = gI.Indices.i[prim];
	mat3 nm = transpose(mat3(gI.ModelInv));
	for (int k = 0; k < 3; k++) {
		Vertex v = gI.Vertices.v[idx[k]];
		gP[k] = (gI.Model * vec4(v.P, 1.0)).xyz;
		vec3 vn = NormalOf(v), vt = UnpackTangent(v.PackedT), vb = UnpackTangent(v.PackedB);
		vec3 n = nm * vn, t = nm * vt, b = nm * vb;
		// (as long as in the mesh: the middle points of cut edges are shorter than 1, the interpolation does not notice them)
		gN[k] = n * (length(vn) / max(length(n), 1e-12));
		gT[k] = t * (length(vt) / max(length(t), 1e-12));
		gB[k] = b * (length(vb) / max(length(b), 1e-12));
		gUV3[k] = v.UV;
		gUV13[k] = v.UV1;
		gColor3[k] = ColorOf(v);
	}
	gE1 = gP[1] - gP[0];
	gE2 = gP[2] - gP[0];
	gNg = cross(gE1, gE2);
	// Outwards is where the vertex normals say (inverted windings, mirrored objects)
	if (dot(gNg, gN[0] + gN[1] + gN[2]) < 0.0) gNg = -gNg;
}

// Footprint of the ray: texture detail and derivatives
void lnxFootprint(out vec2 dx, out vec2 dy) {
	float area = max(length(gNg), 1e-20);
	vec3 n = gNg / area;
	float facing = max(abs(dot(n, gRayD)), 0.05);
	vec2 u1 = gUV3[1] - gUV3[0], u2 = gUV3[2] - gUV3[0];
	float uvArea = abs(u1.x * u2.y - u1.y * u2.x);
	gLod = log2(max(gCone / sqrt(facing), 1e-9)) + 0.5 * log2(max(uvArea / area, 1e-20));
	vec3 ax, ay;
	if ((gRayKind & RAY_CAMERA) != 0u) { ax = F.CamRight.xyz; ay = F.CamUp.xyz; }
	else basis(gRayD, ax, ay);
	float d = dot(n, gRayD);
	d = abs(d) < 0.05 ? (d < 0.0 ? -0.05 : 0.05) : d;
	vec3 px = ax * gCone, py = ay * gCone;
	px -= gRayD * (dot(px, n) / d);
	py -= gRayD * (dot(py, n) / d);
	float d00 = dot(gE1, gE1), d01 = dot(gE1, gE2), d11 = dot(gE2, gE2);
	float inv = 1.0 / max(d00 * d11 - d01 * d01, 1e-24);
	dx = vec2(d11 * dot(px, gE1) - d01 * dot(px, gE2), d00 * dot(px, gE2) - d01 * dot(px, gE1)) * inv;
	dy = vec2(d11 * dot(py, gE1) - d01 * dot(py, gE2), d00 * dot(py, gE2) - d01 * dot(py, gE1)) * inv;
}
