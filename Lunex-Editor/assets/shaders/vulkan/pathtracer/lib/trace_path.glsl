// The general path: main() of path.rgen and of the split variants (SPLIT, SPLIT_NEXT, SPLIT_ONE)
// The state of a path is kept as small as possible: whatever is alive when a ray is traced goes to
// memory and back (the traversal itself costs almost nothing). Light of the first surface goes
// straight to the images
// Needs: transport.glsl, split.glsl when SPLIT (included before by the stage)

// Clean glass and mirrors: in real time the visible surface is the one behind them (what the filter works on).
// The way there is always the same one; a second path brings what the others give
const uint EXTRA = 256u;

void body() {
#ifdef SPLIT_NEXT
	uint at = QI[gl_LaunchIDEXT.x];
	ivec2 px;
	int base, spp = 1;
	bool second;
	recordOwner(at, px, base, second);
	float emitted = 0.0, firstHit = 0.0;
#else
	ivec2 px = ivec2(gl_LaunchIDEXT.xy);
#ifdef SPLIT
	bool listed = (Batch.w & 65536) != 0;
#ifdef SPLIT_ONE
	{
		uint at = QI[complexList() + gl_LaunchIDEXT.x];
		px = ivec2(at % uint(F.Size.x), at / uint(F.Size.x));
		if (gl_LaunchIDEXT.z == 0u && !noLayers()) PR[recordOf(px, int(gl_LaunchIDEXT.y))].Info = 0u;
	}
	int base = Batch.x + int(gl_LaunchIDEXT.y), spp = 1, layer = int(gl_LaunchIDEXT.y), path0 = int(gl_LaunchIDEXT.z);
#else
	if (listed) {
		uint at = QI[((Batch.w & 131072) != 0 ? overflowList() : complexList()) + gl_LaunchIDEXT.x];
		px = ivec2(at % uint(F.Size.x), at / uint(F.Size.x));
		if (!noLayers()) for (int k = 0; k < Batch.y; k++) PR[recordOf(px, k)].Info = 0u;
		if (F.Adapt2.z > 0.5) QI[moreHeads() + at] = 0xFFFFFFFFu;
		// (what will be seen is not known yet: where it was in the last frame will do. For paths that cost c times more the best number is sqrt(c) times smaller)
		if (F.Adapt.y > 0.0 && (Batch.w & 131072) == 0) chooseMore(px, imageLoad(uImg[IMG_MOTION], px), vec2(0.35));
	}
	int base = Batch.x, spp = Batch.y + (listed ? moreSamples(px) : 0);
#endif
#else
	int base = 0, spp = max(F.Quality.y, 1);
#endif
#endif
	int guideImg = (F.Counts.w & 1) == 0 ? IMG_GUIDE0 : IMG_GUIDE1;
#ifndef SPLIT_NEXT
#ifdef SPLIT
	if (!listed) for (int k = 0; k < spp; k++) PR[recordOf(px, k)].Info = 0u;
	if (base == 0
#ifdef SPLIT_ONE
		&& path0 == 0
#endif
	) {
#else
	{
#endif
	imageStore(uImg[IMG_DALB], px, vec4(0.02, 0.02, 0.02, 0.0));
	imageStore(uImg[IMG_SALB], px, vec4(0.02, 0.02, 0.02, 1.0));
	imageStore(uImg[guideImg], px, vec4(0.0, 0.0, 1e6, 0.0));
	imageStore(uImg[IMG_MOTION], px, vec4(0.0));
	imageStore(uImg[IMG_DIFF], px, vec4(0.0));
	imageStore(uImg[IMG_SPEC], px, vec4(0.0));
	imageStore(uImg[IMG_EMIT], px, vec4(0.0));
	imageStore(uImg[IMG_SUN], px, vec4(0.0));
	}
#endif
	gPx = uvec2(px);

#ifndef SPLIT_NEXT
	const bool second = false;
#endif
#ifdef SPLIT_ONE
	int paths = path0 + 1;
	for (int path = path0; path < path0 + 1; path++) {
#else
	int paths = spp;
	for (int path = 0; path < paths; path++) {
#endif
		int smp = base + path % spp;
		pathSeed(px, smp, second || path >= spp);
		gDim = 0u;
		vec3 o = vec3(0.0), d = vec3(0.0, 0.0, 1.0);
#ifndef SPLIT_NEXT
		{
			vec4 u0 = rnd4();
			// Same sub-pixel offset for the whole image in real time (TAA), free when accumulating
			cameraRay(vec2(px) + 0.5 + (F.Accum.z != 0 ? u0.xy - 0.5 : F.Jitter.xy), u0, o, d);
		}
#endif
		vec3 firstO = o, firstD = d;
		float share = 1.0;                // of the light found next: what the reservoirs do not bring
		float throughDist = 0.0, throughRest = 0.0, throughBend = 0.0, throughId = 0.0;   // what was looked through so far: distance to it, from there on, curvature
		// Path state: o, d, T, Lo, lastPdf, straight, bits, flags, cone, medium
		vec3 T = vec3(1.0), Lo = vec3(0.0);
		float lastPdf = -1.0;     // < 0: emission counts whole (camera, mirrors, refraction)
		float straight = 0.0;     // distance behind the origin where the last real vertex is (straight-through surfaces)
		uint bits = RAY_CAMERA;   // kind of ray | depth << 8 | diffuse << 16 | glossy << 20 | straight << 24 | transmission << 28
		uint flags = path >= spp ? PRIMARY | EXTRA : PRIMARY;
		uint cones = packHalf2x16(vec2(F.PixelCone.x, F.PixelCone.y * 1000.0));
		uint medium[5];

#ifdef SPLIT_NEXT
		bool crossed;             // the air of its first segment counted already
		{
			PathRec r = PR[at];
			vec4 tp = vec4(unpackHalf2x16(r.TP.x), unpackHalf2x16(r.TP.y));
			o = r.O; d = unpackDir(r.D); T = tp.rgb; lastPdf = tp.w; share = recShare(r.Info); cones = r.Cones; bits = recBits(r.Path, r.Info);
			flags = r.Path & 255u;
			if (second) flags |= EXTRA;
			gDim = r.Info & 0x3FFu;
			gTMax = r.Hit;
			crossed = r.Hit < HIT_UNKNOWN;
		}
		for (int seg = 1; seg < F.Quality.x + 24; seg++) {
#else
		for (int seg = 0; seg < F.Quality.x + 24; seg++) {
#endif
			uint depth = (bits >> 8) & 255u;
			bool primary = (flags & PRIMARY) != 0u;
			// (the cache keeps the light of surfaces: not what a medium adds and takes on the way there)
			// (split, real time: the cache may end a path that crosses air, that is counted up to it. What is before the first
			// surface belongs to air.rgen, and the passes before this one may have crossed the first segment already)
#if defined(SPLIT_NEXT)
			bool media = !(seg == 1 && crossed), air = airOn() && media;
			const bool airEnds = false;
#elif defined(SPLIT)
			bool media = !(primary && throughDist <= 0.0), air = airOn() && media;
			const bool airEnds = false;
#else
			const bool media = true;
			bool air = airOn(), airEnds = air || volumesOn();
#endif
			bool mayEnd = (F.Quality.z & FLAG_CACHE) != 0 && depth >= 1u && (flags & (SCATTERED | IN_VOLUME | SUPPRESS)) == SCATTERED && !airEnds;
			{
				vec2 c = unpackHalf2x16(cones);
				trace(o, d, bits, c.x, c.y * 0.001, seg == 0, mayEnd);
			}
			pathSeed(px, smp, second || path >= spp);
			float tHit = gCached ? gCachedT : payload.t < 0.0 ? 1e6 : payload.t;
			if (depth == 1u && (flags & (64u | EXTRA)) == 0u) {
				flags |= 64u;
#ifdef SPLIT_NEXT
				firstHit = min(tHit, 1000.0);
#else
				if ((flags & CH_DIFFUSE) != 0u) addImage(IMG_DIFF, px, vec4(0.0, 0.0, 0.0, min(tHit, 1000.0)));
				else addImage(IMG_SPEC, px, vec4(0.0, 0.0, 0.0, min(tHit, 1000.0)));
#endif
			}

			// ---- Medium between surfaces: inside a volumetric object, else the local volumes and the air of the world ----
			bool counted = primary && (flags & EXTRA) != 0u;   // already in the other path
			bool inObject = (flags & IN_VOLUME) != 0u;
			// (what the camera sees straight of the gas is drawn over the image. Its fire lights rough surfaces as a light of the scene)
			if (gasOn() && media && !inObject && !(primary && throughDist <= 0.0)) {
				float thin;
				vec3 k = safe(T * gasSegment(o, d, tHit, gasFire(lastPdf), lastPdf <= 0.0 ? GAS_SHARP : GAS_BLURRED, thin));
				T *= thin;
				if (!counted && max3(k) > 0.0) {
					if (primary) addImage(IMG_EMIT, px, vec4(k, max3(k))); else Lo += depth > 0u ? clampLuma(k, F.Params.x) : k;
				}
			}
			bool local = volumesOn() && media && !inObject;
			if (inObject || air || local) {
				float dist = 1e30;       // where the path scatters (>= tHit: it goes on to the surface or the sky)
				float g = 0.0;
				vec3 glow = vec3(0.0);   // light the medium gives off along the segment, toward its origin
				// Local volumes (smoke, clouds, particle media) first: where they would take the path; the air
				// then runs up to there, and whichever scatters first takes it
				float tEnd = tHit;
				bool localHit = false;
				vec3 localAlbedo = vec3(1.0);
				float localG = 0.0;
				if (local) {
					// (unlike the thin air, smoke is dense enough to be the first thing a pixel sees: a path that
					// scatters in it gives the filter its guides there, as inside a volumetric object)
					float tc;
					MediumPoint mp;
					vec3 emitted = vec3(0.0);
					localHit = volumeCollide(o, d, tHit, tc, mp, emitted);
					glow += T * emitted;
					if (localHit) { tEnd = tc; localAlbedo = mp.scatter / max(mp.density, 1e-8); localG = mp.g; }
				}
				if (inObject) {
					vec2 m0 = unpackHalf2x16(medium[0]), m1 = unpackHalf2x16(medium[1]), m2 = unpackHalf2x16(medium[2]), m3 = unpackHalf2x16(medium[3]), m4 = unpackHalf2x16(medium[4]);
					vec3 volA = vec3(m0, m1.x), volS = vec3(m1.y, m2), volE = vec3(m3, m4.x);
					g = m4.y;
					vec3 sigmaT = volA + volS;
					glow += T * mediumGlow(volE, sigmaT, min(tHit, 100.0));
					vec3 tr = exp(-sigmaT * tHit);
					if (max3(volS) > 0.0) {
						vec4 u = rnd4();
						int ch = min(int(u.x * 3.0), 2);
						dist = sigmaT[ch] > 1e-6 ? -log(max(1.0 - u.y, 1e-7)) / sigmaT[ch] : 1e30;
						if (dist < tHit) {
							vec3 trd = exp(-sigmaT * dist);
							T *= volS * trd / max((sigmaT.r * trd.r + sigmaT.g * trd.g + sigmaT.b * trd.b) / 3.0, 1e-8);
						}
						else T *= tr / max((tr.r + tr.g + tr.b) / 3.0, 1e-8);
					}
					else T *= tr;
				}
				else if (air) {
					// Air, up to its reach (the sky is that far) or a local volume: densities integrated along the ray
					g = F.VolScatter.w;
					vec3 sigmaS = F.VolScatter.rgb, sigmaT = sigmaS + F.VolAbsorb.rgb;
					float seg = min(tEnd, airReach());
					float depthSeg = airDepth(o, d, seg);
					glow += T * mediumGlow(F.VolEmission.rgb, sigmaT, depthSeg);
					vec4 u = rnd4();
					if (primary) {
						vec3 trSeg = exp(-sigmaT * depthSeg);
						// The first segment keeps its surface (the guides of the filter): what the air scatters
						// toward the camera is estimated at one point of it, the path goes on
						if (!counted && depthSeg > 0.0 && max3(sigmaS) > 0.0) glow += clampLuma(safe(T * airScatter(o, d, seg, depthSeg, trSeg, u)), F.Params.x);
						T *= trSeg;
					}
					else airTurns(o, d, tEnd, u, T, dist);
				}
				// The local volume took the path before the air did
				if (localHit && dist >= tEnd) { dist = tEnd; T *= localAlbedo; g = localG; }
				if (!counted && max3(glow) > 0.0) {
					if (primary) addImage(IMG_EMIT, px, vec4(glow, 0.0)); else Lo += glow;
				}
				// Scattered: the path turns at p (in-scattering of one light, then a direction by the phase)
				if (dist < tHit) {
					if (counted) break;
					vec3 p = o + d * dist;
					if (primary) {
						vec4 pc = F.PrevViewProj * vec4(p, 1.0), cc = F.ViewProj * vec4(p, 1.0);
						if (smp == 0) {
							imageStore(uImg[guideImg], px, makeGuide(-d, 1.0, distance(p, F.CamPos.xyz), 0.5));
							imageStore(uImg[IMG_DALB], px, vec4(1.0, 1.0, 1.0, 0.0));
							imageStore(uImg[IMG_SALB], px, vec4(1.0));
							imageStore(uImg[IMG_MOTION], px, vec4(pc.xy / pc.w * 0.5 - cc.xy / cc.w * 0.5, distance(p, F.PrevCamPos.xyz), identityHash(0.5)));
						}
						flags = (flags & ~PRIMARY) | CH_DIFFUSE;
					}
					Lo += clampLuma(safe(T * mediumLight(p, d, g)), F.Params.x);
					d = hgSample(d, g, rnd4().xy);
					o = p;
					lastPdf = -1.0;
					straight = 0.0;
					flags = (flags | SCATTERED) & ~(SUPPRESS | FOCUSED);
					bits = (bits & 0xFFFFFF00u) | RAY_DIFFUSE | RAY_REFLECTION;
					bits += 1u << 8;
					if (int(depth) + 1 > F.Quality.x) break;
					float q = clamp(max3(T), 0.05, 0.95);
					if (depth > 2u) { if (rnd4().x > q) break; T /= q; }
					continue;
				}
			}
			if (gCached) {
#ifdef SPLIT_NEXT
				atomicAdd(QCmd[6].w, 1u);
#endif
				vec3 k = safe(T * gCachedL);
				Lo += depth > 1u ? clampLuma(k, F.Params.x) : k;
				break;
			}

			// ---- Sky ----
			if (payload.t < 0.0) {
				if (counted) break;
				if (primary) {
					vec3 c = F.Background.a > 0.5 ? (throughDist > 0.0 ? envSeen(d, 0.0) : envSky(d, 0.0)) : F.Background.rgb;
					addImage(IMG_EMIT, px, vec4(T * c, F.Background.a > 0.5 ? max3(T * c) * smoothstep(6.0, 16.0, max3(c)) : 0.0));
					if (smp == 0 && depth == 0u && throughDist <= 0.0) {
						vec4 pc = F.PrevViewProj * vec4(d, 0.0), cc = F.ViewProj * vec4(d, 0.0);
						if (F.CamPos.w < 0.5 && pc.w > 0.0 && cc.w > 0.0) imageStore(uImg[IMG_MOTION], px, vec4(pc.xy / pc.w * 0.5 - cc.xy / cc.w * 0.5, 1e6, 0.0));
					}
				}
				else if ((flags & SUPPRESS) == 0u) {
					vec3 c = envSeen(d, 0.0) * F.EnvDist.w;
					float w = 1.0;
					if ((flags & FOCUSED) != 0u && F.EnvDist.z > 0.0) w = causticLimit(c);
					if (lastPdf > 0.0 && F.EnvDist.z > 0.0) w *= powerHeuristic(lastPdf, envPdf(d) * categoryOf(depth));
					vec3 k = safe(T * c * (F.EnvDist.z > 0.0 ? w * share : w));
					Lo += depth > 0u ? clampLuma(k, F.Params.x) : k;
				}
				break;
			}

			Surf s = unpackSurface(payload, o, d);
			bool through = primary && depth == 0u && (bits >> 28) < 8u && ((bits >> 20) & 15u) < 8u && lookThrough(s);
			if (counted && !through) break;
			{ vec2 c = unpackHalf2x16(cones); c.x += c.y * 0.001 * payload.t; cones = packHalf2x16(c); }

			// ---- Emission ----
			if (max3(s.emission) > 0.0 && !counted) {
				float w = 1.0;
				bool counts = true;
				bool scattered = (flags & SCATTERED) != 0u;
				if (!primary) {
					if ((flags & SUPPRESS) != 0u) counts = false;
					else if (scattered && (F.Quality.z & FLAG_NO_EMISSIVE_LIGHT) != 0) counts = false;
					else if (lastPdf > 0.0) {
						float lp = emissivePdf(s.inst, s.prim, o - d * straight, s.P) * categoryOf(depth);
						if (lp > 0.0) w = powerHeuristic(lastPdf, lp);
					}
					w *= scattered || lastPdf > 0.0 ? F.Params.w : 1.0;
					if ((flags & FOCUSED) != 0u) w *= causticLimit(s.emission * F.Params.w);
				}
				if (counts) {
					vec3 k = safe(T * s.emission * (I[s.inst].Light >= 0 ? w * share : w));
					if (primary) addImage(IMG_EMIT, px, vec4(k, max3(k)));
					else {
						if (scattered) k = clampLuma(k, F.Params.x);
#ifdef SPLIT_NEXT
						else emitted += max3(k);
#else
						else addImage(IMG_EMIT, px, vec4(0.0, 0.0, 0.0, max3(k)));
#endif
						Lo += k;
					}
				}
			}

			if (mayEnd && cacheable(s)) {
				int level;
				vec3 L;
				uint tk = TNOW();
				bool known = payload.t > cacheVoxel(o, level) && cacheGet(cacheJitter(s.P, s.Ng), s.Ng, L);
				TADD(9, tk);
				if (known) {
#ifdef SPLIT_NEXT
					atomicAdd(QCmd[6].w, 1u);
#endif
					COUNT(cSaved);
					vec3 k = safe(T * L);
					Lo += depth > 1u ? clampLuma(k, F.Params.x) : k;
					break;
				}
			}
			lobeProbabilities(s);
			vec4 u = rnd4();

			// Fully transparent so far: the next surface is still the visible one
			bool invisible = primary && s.trans > 0.99 && !s.refr && (s.mirror || s.rough <= 0.05) && s.specScale <= 0.0 && max3(s.F0) <= 0.0;

			// Curved glass and mirrors bring what they show close to them
			bool reuse = primary && depth == 0u && !through && throughDist <= 0.0 && !counted && s.translucent < 0.01 && max3(s.diffuse) > 0.003 && (F.Quality.z & FLAG_REUSE) != 0;
			float rest = throughRest + payload.t, seemDist = throughDist + rest / (1.0 + 2.0 * throughBend * rest);
			if (primary && !invisible && smp == 0 && !counted) {
				float nv = clamp(dot(s.N, s.V), 0.0, 1.0);
				vec3 dAlb = s.diffuse * mix(vec3(1.0), s.sssAlbedo / max(s.diffuse, vec3(1e-3)), s.sssWeight * step(1e-3, max3(s.diffuse)));
				vec3 sAlb = envBRDF(s.F0, s.f90, s.rough, nv) + vec3(s.coat * 0.05) + s.sheen * s.sheenTint * 0.1;
				if (s.trans > 0.0) sAlb = mix(sAlb, vec3(1.0), s.trans);
				if (F.Quality.w > 0 && F.Quality.w < 7) dAlb = sAlb = vec3(1.0);
				// Tint of what is in front (colored transparent surfaces, absorption) is part of the albedo: the light behind filters clean
				vec3 tint = max(T, vec3(0.02));
				// (alpha: diffuse light per unit of this albedo that reservoirs bring, 0 = none here)
				float kd = 0.0;
				if (reuse) {
					vec3 f = (1.0 - schlick(s.F0, s.f90, sqrt(clamp(0.5 + 0.5 * nv, 0.0, 1.0)))) * s.diffuse * ((1.0 - s.translucent) * (1.0 - s.sssWeight));
					if (s.coat > 0.0) f *= s.coatTint * (1.0 - s.coat * (s.coatF0 + (1.0 - s.coatF0) * pow5(1.0 - nv)));
					kd = luma(T * f) / luma(max(dAlb * tint, vec3(0.02)));
				}
#ifdef SPLIT
				if (throughDist > 0.0 && mediaOn()) kd = -throughDist;   // (for air.rgen, that puts the 0 back: where its part ends)
#endif
				imageStore(uImg[IMG_DALB], px, vec4(max(dAlb * tint, vec3(0.02)), kd));
				bool behind = throughDist > 0.0;
				// (what the glass itself reflects goes to the specular image: not divided by anything)
				imageStore(uImg[IMG_SALB], px, through || behind ? vec4(1.0, 1.0, 1.0, s.rough) : vec4(max(sAlb * tint, vec3(0.02)), s.mirror ? 0.0 : s.rough));
				imageStore(uImg[guideImg], px, !behind ? makeGuide(s.N, through ? 0.12 : s.mirror ? 0.0 : s.rough, distance(s.P, F.CamPos.xyz), I[s.inst].Identity)
					// Behind glass or in a mirror: as far as the light came, the .25 says so
					: makeGuide(s.N, through ? 0.12 : max(s.rough, 0.12), seemDist, mod(throughId * 31.0 + I[s.inst].Identity, 1000000.0) + 1.25));
				uvec3 idx = I[s.inst].Indices.i[s.prim];
				VertexRef pv = I[s.inst].PrevVertices;
				vec2 b = unpackUnorm2x16(payload.bary);
				vec3 prev = pv.v[idx.x].P * (1.0 - b.x - b.y) + pv.v[idx.y].P * b.x + pv.v[idx.z].P * b.y;
				prev = (I[s.inst].PrevModel * vec4(prev, 1.0)).xyz;
				vec3 now = s.P;
				if (throughDist > 0.0) {
					// Where it appears to be. (Through glass it moves as it does; the movement in a mirror is not followed)
					now = firstO + firstD * seemDist;
					prev = (bits & RAY_TRANSMISSION) != 0u ? now + prev - s.P : now;
				}
				vec4 pc = F.PrevViewProj * vec4(prev, 1.0), cc = F.ViewProj * vec4(now, 1.0);
				imageStore(uImg[IMG_MOTION], px, vec4(pc.xy / pc.w * 0.5 - cc.xy / cc.w * 0.5, distance(prev, F.PrevCamPos.xyz), identityHash(!behind ? I[s.inst].Identity : mod(throughId * 31.0 + I[s.inst].Identity, 1000000.0) + 1.25)));
				if (F.Quality.w > 0 && F.Quality.w < 7) {
					vec3 debug = vec3(0.0);
					switch (F.Quality.w) {
						case 1: debug = s.base; break;
						case 2: debug = s.N * 0.5 + 0.5; break;
						case 3: debug = vec3(s.rough, s.metallic, s.trans); break;
						case 4: debug = s.emission; break;
						case 5: debug = vec3(b, 0.0); break;
						case 6: debug = vec3(hashU(uint(s.inst) * 3u + 1u) & 255u, hashU(uint(s.inst) * 7u + 2u) & 255u, hashU(uint(s.inst) * 11u + 3u) & 255u) / 255.0; break;
					}
					imageStore(uImg[IMG_EMIT], px, vec4(debug, 0.0));
					break;
				}
			}
			if (int(depth) >= F.Quality.x) break;

			// ---- Direct light ----
			vec3 nD, nS;
			float category = 1.0;
			Jobs J;
			J.n = 0;
			bool caster = causticsOn() && isCaster(s.inst);
			if (causticsOn()) causticSeen(s);
			gFocusing = caster && (flags & SCATTERED) != 0u && focuses(s);
			gApart = primary && !through && throughDist <= 0.0 && (F.Quality.z & FLAG_DIRECT) != 0;
			gUnshadowed = vec3(0.0);
			gReuse = reuse && !invisible;
			if (!invisible && !counted) {
				uint td = TNOW();
				directLight(s, depth == 0u || (flags & (EXTRA | SCATTERED)) == EXTRA, J, category);
				pickJob(J);
				TADD(5, td);
				if (gApart) addImage(IMG_SUN, px, vec4(safe(T * gUnshadowed), 1.0));
				gApart = gReuse = false;
				vec3 cD, cS;
				uint tg = TNOW();
				gatherCaustics(s, cD, cS);
				TADD(10, tg);
				if (primary) {
					if (max3(cD) > 0.0) addImage(IMG_DIFF, px, vec4(safe(T * cD), 0.0));
					if (max3(cS) > 0.0) addImage(IMG_SPEC, px, vec4(safe(T * cS), 0.0));
				}
				else Lo += (flags & SCATTERED) != 0u ? clampLuma(safe(T * (cD + cS)), F.Params.x) : safe(T * (cD + cS));
			}

			// ---- Next direction ----
			float boost = 1.0;
			if (through) {
				float major = luma(specularF(s, clamp(dot(s.N, s.V), 0.0, 1.0)));
				bool reflection = major > 0.5 || s.trans < 0.5;
				bool both = s.trans > 0.5 && major < 0.999;
				if (both && !counted && paths == spp) paths = 2 * spp;
				if (counted) {
					// Here, or at a surface further on (inside there is usually one more, with the reflection of normal incidence)
					float minor = min(major, 1.0 - major), leave = minor / (minor + 0.05);
					if (both && rnd4().x < leave) { reflection = !reflection; flags &= ~PRIMARY; boost = 1.0 / leave; }
					else if (both) boost = 1.0 / (1.0 - leave);
				}
				onlyLobe(s, reflection);
			}
			uint tb = TNOW();
			Sample sm = sampleBsdf(s, u);
			TADD(6, tb);
			vec3 hitP = s.P, hitNg = s.Ng;
			if (J.n > 0) {
				gSeparate = primary && (F.Quality.z & FLAG_DIRECT) != 0;
				traceJobs(J, hitP, hitNg, nD, nS);
				gSeparate = false;
				if (through) addImage(IMG_EMIT, px, vec4(safe(T * (nD + nS)), 0.0));
				else if (primary) { if (max3(gSunLight) > 0.0) addImage(IMG_SUN, px, vec4(safe(T * gSunLight), 0.0)); addImage(IMG_DIFF, px, vec4(safe(T * nD), 0.0)); addImage(IMG_SPEC, px, vec4(safe(T * nS), 0.0)); }
				else Lo += clampLuma(safe(T * (nD + nS)), F.Params.x);
			}
			if (!sm.ok) break;
			T *= boost;
			if (sm.lobe != LOBE_STRAIGHT) share = reuse && !invisible && sm.lobe != LOBE_SUBSURFACE && sm.lobe != LOBE_TRANSMIT ? sm.spec : 1.0;
			if (through && (flags & PRIMARY) != 0u) {
				if (throughDist > 0.0) throughRest += payload.t;
				else {
					throughDist = payload.t;
					uvec3 idx = I[s.inst].Indices.i[s.prim];
					Vertex a = I[s.inst].Vertices.v[idx.x], b = I[s.inst].Vertices.v[idx.y];
					vec3 edge = (I[s.inst].Model * vec4(a.P - b.P, 0.0)).xyz;
					throughBend = length(normalize(NormalOf(a)) - normalize(NormalOf(b))) / max(length(edge), 1e-5);
				}
				throughId = mod(throughId * 31.0 + I[s.inst].Identity, 1000000.0);
			}
			if (primary && !invisible && !through)
				flags = (flags & ~PRIMARY) | (sm.lobe == LOBE_DIFFUSE || sm.lobe == LOBE_TRANSLUCENT || sm.lobe == LOBE_SUBSURFACE ? CH_DIFFUSE : CH_SPECULAR);
			bool across = sm.lobe == LOBE_TRANSMIT || sm.lobe == LOBE_STRAIGHT;
			vec2 cn = unpackHalf2x16(cones);
			if (sm.lobe == LOBE_SUBSURFACE) {
				vec3 P, N;
				uint ts = TNOW();
				vec3 w = subsurface(hitP, s.N, hitNg, s.inst, s.sssAlbedo, s.sssRadius, P, N);
				TADD(7, ts);
				T *= w * sm.weight;
				if (max3(T) <= 0.0) break;
				// Leaves as diffuse light
				Surf e;
				e.inst = s.inst; e.prim = -1; e.metallic = 0.0; e.rough = 1.0; e.ax = e.ay = 1.0; e.ior = 1.5; e.refr = false; e.front = true; e.specScale = 0.0; e.base = vec3(1.0);
				e.P = P; e.N = N; e.Ng = N; e.V = N;
				basis(N, e.T, e.B);
				e.diffuse = vec3(1.0); e.F0 = vec3(0.0); e.f90 = 0.0; e.trans = 0.0; e.mirror = false; e.sssWeight = 0.0; e.translucent = 0.0; e.coat = 0.0; e.sheen = 0.0;
				e.pD = 1.0; e.pS = e.pT = e.pC = e.pH = e.pL = e.pX = 0.0;
				gFocusing = gApart = gReuse = false;
				directLight(e, depth == 0u, J, category);
				pickJob(J);
				vec3 cD, cS;
				gatherCaustics(e, cD, cS);
				traceJobs(J, P, N, nD, nS);
				vec3 k = safe(T * (nD + cD));
				Lo += depth > 0u ? clampLuma(k, F.Params.x) : k;
				vec4 uc = rnd4();
				o = offsetRay(P, N);
				d = cosineSample(N, uc.xy);
				lastPdf = max(dot(N, d), 1e-4) / PI;
				straight = 0.0;
				bits = ((bits & 0xFFFFFF00u) | RAY_DIFFUSE | RAY_REFLECTION) + (1u << 16);
				flags = (flags | SCATTERED) & ~(SUPPRESS | FOCUSED);
				cn.y = max(cn.y, 250.0);
			}
			else {
				T *= sm.weight;
				straight = sm.lobe == LOBE_STRAIGHT ? straight + payload.t : 0.0;
				o = offsetRay(hitP, across || sm.lobe == LOBE_TRANSLUCENT ? -hitNg : hitNg);
				d = sm.L;
				if (across) {
					// Refracted light is only found by following it (shadow rays go straight through glass,
					// so after a diffuse bounce they already counted it)
					if (sm.lobe == LOBE_TRANSMIT && s.refr && (flags & SCATTERED) != 0u) {
						if (caster) flags = (flags | FOCUSED) & ~SUPPRESS;
						else if ((F.Quality.z & FLAG_TINTED_SHADOWS) != 0 && (flags & FOCUSED) == 0u) flags |= SUPPRESS;
					}
					if (sm.lobe == LOBE_STRAIGHT) { if (((bits >> 24) & 15u) < 15u) bits += 1u << 24; }
					else {
						lastPdf = -1.0;
						bits = (bits & 0xFFFFFF00u) | RAY_TRANSMISSION | (sm.delta ? RAY_SINGULAR : RAY_GLOSSY);
						if ((bits >> 28) < 15u) bits += 1u << 28;
						if (!sm.delta) cn.y = max(cn.y, s.rough * s.rough * 500.0);
					}
					// Volume inside the object
					if (max3(s.volA + s.volS + s.volE) > 0.0) {
						if (s.front) {
							flags |= IN_VOLUME;
							medium[0] = packHalf2x16(s.volA.xy); medium[1] = packHalf2x16(vec2(s.volA.z, s.volS.x)); medium[2] = packHalf2x16(s.volS.yz);
							medium[3] = packHalf2x16(s.volE.xy); medium[4] = packHalf2x16(vec2(s.volE.z, s.volG));
						}
						else flags &= ~IN_VOLUME;
					}
					else if (!s.front) flags &= ~IN_VOLUME;
				}
				else if (sm.lobe == LOBE_SPECULAR) {
					lastPdf = sm.delta ? -1.0 : sm.pdf;
					bits = (bits & 0xFFFFFF00u) | RAY_REFLECTION | (sm.delta ? RAY_SINGULAR : RAY_GLOSSY);
					if (((bits >> 20) & 15u) < 15u) bits += 1u << 20;
					if (caster && (flags & SCATTERED) != 0u && focuses(s)) flags = (flags | FOCUSED) & ~SUPPRESS;
					else flags &= ~FOCUSED;
					if (!sm.delta) { flags &= ~SUPPRESS; if (s.rough > 0.25) flags |= SCATTERED; cn.y = max(cn.y, s.rough * s.rough * 500.0); }
				}
				else {
					lastPdf = sm.pdf;
					bits = (bits & 0xFFFFFF00u) | RAY_DIFFUSE | (sm.lobe == LOBE_TRANSLUCENT ? RAY_TRANSMISSION : RAY_REFLECTION);
					if (((bits >> 16) & 15u) < 15u) bits += 1u << 16;
					flags = (flags | SCATTERED) & ~(SUPPRESS | FOCUSED);
					cn.y = max(cn.y, 250.0);
				}
			}
			cones = packHalf2x16(cn);
			if (sm.lobe == LOBE_STRAIGHT || (through && (flags & PRIMARY) != 0u)) { if (seg > F.Quality.x + 18) break; }
			else {
				if (((bits >> 8) & 255u) < 255u) bits += 1u << 8;
				depth++;
				COUNT(cBounce);
			}
			// Russian roulette
			if (depth >= 1u) {
				float q = clamp(max3(T) * (depth == 1u ? 1.5 : 1.0), 0.05, 1.0);
				if (q < 1.0) { if (rnd4().x > q) break; T /= q; }
			}
			if (max3(T) < 1e-5) break;
#if defined(SPLIT) && !defined(SPLIT_NEXT)
			// The rest of the path belongs to the next passes
			if (depth == 1u && path < spp && !noLayers() && (flags & (IN_VOLUME | PRIMARY)) == 0u && straight == 0.0) {
				PR[recordOf(px,
#ifdef SPLIT_ONE
					layer
#else
					path
#endif
				)] = makeRec(o, d, flags, bits, T, lastPdf, share, unpackHalf2x16(cones), gDim);
				break;
			}
			if (depth == 1u && (path >= spp || noLayers()) && F.Adapt2.z > 0.5 && (flags & (IN_VOLUME | PRIMARY)) == 0u && straight == 0.0) {
				uint slot = atomicAdd(QCmd[3].w, 1u);
				if (slot < uint(F.Adapt2.x)) {
					atomicMax(QCmd[3].x, (slot + 32u) / 32u);
					uint pix = uint(px.y) * uint(F.Size.x) + uint(px.x);
					PR[moreRecords() + slot] = makeRec(o, d, flags, bits, T, lastPdf, share, unpackHalf2x16(cones), gDim);
#ifdef SPLIT_ONE
					QI[morePixels() + slot] = pix | (uint(path < spp ? layer : 8 | layer) << 28);
					QI[moreNext() + slot] = atomicExchange(QI[moreHeads() + pix], slot);
#else
					QI[morePixels() + slot] = pix | (uint(path < spp ? path : 8 | (path % spp)) << 28);
					QI[moreNext() + slot] = QI[moreHeads() + pix];
					QI[moreHeads() + pix] = slot;
#endif
					// (what it found until here)
					if ((flags & CH_DIFFUSE) != 0u) addImage(IMG_DIFF, px, vec4(Lo, 0.0)); else addImage(IMG_SPEC, px, vec4(Lo, 0.0));
					Lo = vec3(0.0);
					break;
				}
			}
#endif
		}
#ifdef SPLIT_NEXT
		PR[at].O = Lo; PR[at].TP.x = floatBitsToUint(emitted); PR[at].Hit = firstHit;
		PR[at].Info = REC_DONE;
		return;
#else
		if ((flags & CH_DIFFUSE) != 0u) addImage(IMG_DIFF, px, vec4(Lo, 0.0));
		else if ((flags & (CH_SPECULAR | EXTRA)) != 0u) addImage(IMG_SPEC, px, vec4(Lo, 0.0));
		else addImage(IMG_EMIT, px, vec4(Lo, 0.0));
#endif
	}
#ifdef PT_COUNT
	atomicAdd(Cnt[0], cRadiance); atomicAdd(Cnt[1], cShadow); atomicAdd(Cnt[2], cSss); atomicAdd(Cnt[3], cCall);
	atomicAdd(Cnt[4], uint(spp)); atomicAdd(Cnt[5], cBounce); atomicAdd(Cnt[6], cSaved);
#endif

#ifndef SPLIT
	finishPixel(px, spp);
#endif
}
void main() {
	uint t0 = TNOW();
	body();
#ifdef SPLIT_ONE
	uint to = oneResults() + ((gl_LaunchIDEXT.x * uint(Batch.y) + gl_LaunchIDEXT.y) * 2u + gl_LaunchIDEXT.z) * 16u;
	for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) QI[to + uint(i * 4 + j)] = floatBitsToUint(gOne[i][j]);
#endif
#ifdef PT_CLOCK
	TADD(0, t0);
#ifdef SPLIT_NEXT
	tickFlush(64, gl_LaunchIDEXT.x);
#else
	tickFlush(48, gl_LaunchIDEXT.x);
#endif
#endif
}
