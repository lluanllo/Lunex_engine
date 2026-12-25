// Path state shared by the general path and the split tracer
// Needs: raygen.glsl (included before by the stage)

const uint PRIMARY = 1u, SUPPRESS = 2u, SCATTERED = 4u, IN_VOLUME = 8u, CH_DIFFUSE = 16u, CH_SPECULAR = 32u, FOCUSED = 128u;   // FOCUSED: light found now comes through a caster
// (the samples that only some pixels take have a sequence of their own, three points per frame: a stride of two or
// four of the same one would always fall in the same part of it)
void pathSeed(ivec2 px, int smp, bool extra) {
	gPixelSeed = hashU(uint(px.x) + uint(px.y) * 65537u + (extra ? 0x3C6EF372u : 0u));
	gIndex = uint(F.Accum.x + smp);
	lightSet(px);
	if (F.Adapt.y > 0.0 && smp >= F.Quality.y) {
		gPixelSeed = hashU(gPixelSeed ^ 0x9E3779B9u);
		gIndex = uint(int(F.Adapt.z) + smp - F.Quality.y);
	}
}
#ifdef SPLIT_ONE
// (several threads of the same pixel: each keeps what it adds, and another pass adds it)
vec4 gOne[4] = vec4[](vec4(0.0), vec4(0.0), vec4(0.0), vec4(0.0));
void addImage(int img, ivec2 px, vec4 v) { if (img == IMG_DIFF) gOne[0] += v; else if (img == IMG_SPEC) gOne[1] += v; else if (img == IMG_EMIT) gOne[2] += v; else if (img == IMG_SUN) gOne[3] += v; }
#else
void addImage(int img, ivec2 px, vec4 v) { imageStore(uImg[img], px, imageLoad(uImg[img], px) + v); }
#endif
// Probability of every kind of light at a vertex (all of them at the first one)
float categoryOf(uint depth) {
	if (depth <= 1u) return 1.0;
	int n = (F.Counts.x > 0 ? 1 : 0) + (F.Counts.y > 0 && (F.Quality.z & FLAG_NO_EMISSIVE_LIGHT) == 0 ? 1 : 0) + (F.EnvDist.z > 0.0 ? 1 : 0);
	return n > 1 ? 1.0 / float(n) : 1.0;
}
bool lookThrough(Surf s) {
	return (F.Quality.z & FLAG_THROUGH) != 0 && s.rough < 0.1 && s.coat <= 0.0 && s.sheen <= 0.0 && ((s.trans > 0.95 && s.refr) || s.metallic > 0.95) && max3(s.diffuse) < 0.01;
}
void onlyLobe(inout Surf s, bool reflection) {
	s.pD = s.pC = s.pH = s.pL = s.pX = 0.0;
	s.pS = reflection ? 1.0 : 0.0;
	s.pT = reflection ? 0.0 : 1.0;
}
void finishPixel(ivec2 px, int spp) {
	float inv = 1.0 / float(spp);
	vec4 sumD = imageLoad(uImg[IMG_DIFF], px) * inv, sumS = imageLoad(uImg[IMG_SPEC], px) * inv, sumE = imageLoad(uImg[IMG_EMIT], px) * inv, sumP = imageLoad(uImg[IMG_SUN], px) * inv;

	// Progressive image
	if (F.Accum.z != 0) {
		vec4 prev = F.Accum.y > 0 ? imageLoad(uImg[IMG_ACCUM], px) : vec4(0.0);
		float n = float(F.Accum.y);
		imageStore(uImg[IMG_ACCUM], px, (prev * n + vec4(sumE.rgb + sumD.rgb + sumS.rgb + sumP.rgb, sumE.a) * float(spp)) / (n + float(spp)));
	}
	if (F.Quality.w > 0 && F.Quality.w < 7) { sumE = sumE * float(spp); sumD = sumS = sumP = vec4(0.0); }
	if (F.Quality.w == 7) { sumE = vec4(0.0); sumS = vec4(0.0); }
	if (F.Quality.w == 8) sumE = sumD = sumP = vec4(0.0);
	imageStore(uImg[IMG_DIFF], px, vec4(sumD.rgb / guideAlbedo(imageLoad(uImg[IMG_DALB], px).rgb), sumD.a));
	imageStore(uImg[IMG_SUN], px, vec4(sumP.rgb / guideAlbedo(imageLoad(uImg[IMG_DALB], px).rgb), sumP.a));
	imageStore(uImg[IMG_SPEC], px, vec4(sumS.rgb / guideAlbedo(imageLoad(uImg[IMG_SALB], px).rgb), sumS.a));
	imageStore(uImg[IMG_EMIT], px, sumE);

	// Depth and entity at the pixel center (picking, outline, 2D layers)
	{
		vec3 o, d;
		vec2 ndc = (vec2(px) + 0.5) * F.Size.zw * 2.0 - 1.0;
		vec4 a = F.InvViewProj * vec4(ndc, -1.0, 1.0), b = F.InvViewProj * vec4(ndc, 1.0, 1.0);
		o = a.xyz / a.w;
		d = normalize(b.xyz / b.w - o);
		// Surfaces with alpha that the path went through do not hide the 2D layers (a body only its shadow
		// shows, the holes of a fence, a fading sprite): they are nearer than what the path saw (the guide)
		vec3 fromEye = o - F.CamPos.xyz;
		float seen = imageLoad(uImg[(F.Counts.w & 1) == 0 ? IMG_GUIDE0 : IMG_GUIDE1], px).z * 0.9;
		float nearest = 1e30;   // of all of them: the one a click selects
		float depth = 1.0;
		int entity = -1;
		rayQueryEXT q;
		rayQueryInitializeEXT(q, uScene, gl_RayFlagsNoneEXT, MASK_RADIANCE, o, 0.0, d, 1e7);
		while (rayQueryProceedEXT(q)) {
			if (rayQueryGetIntersectionTypeEXT(q, false) != gl_RayQueryCandidateIntersectionTriangleEXT) continue;
			float t = rayQueryGetIntersectionTEXT(q, false);
			if (length(fromEye + d * t) >= seen) { rayQueryConfirmIntersectionEXT(q); continue; }
			if (t < nearest) { nearest = t; entity = I[rayQueryGetIntersectionInstanceCustomIndexEXT(q, false)].Entity; }
		}
		if (rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionTriangleEXT) {
			float t = rayQueryGetIntersectionTEXT(q, true);
			vec4 c = F.ViewProj * vec4(o + d * t, 1.0);
			depth = clamp(c.z / c.w * 0.5 + 0.5, 0.0, 1.0);
			if (t < nearest) entity = I[rayQueryGetIntersectionInstanceCustomIndexEXT(q, true)].Entity;
		}
		imageStore(uImg[IMG_AUX], px, vec4(depth, intBitsToFloat(entity), 0.0, 0.0));
	}
}
