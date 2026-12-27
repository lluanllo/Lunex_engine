#pragma once

/**
 * @file PathTracerConfig.h
 * @brief Settings of the Lunex Path Tracer (per project: the PathTracer group of the PostProcessPreferences section, Project/Settings/EngineSettings).
 */

#include <string>

namespace Lunex {

	struct PathTracerConfig {
		static constexpr int kVersion = 2;   // of the settings in a project file

		int   MaxBounces = 6;             // light bounces (1 = direct light only)
		int   RealtimeBounces = 6;        // at most, for every image that is not accumulated (moving, or Progressive off)
		int   SamplesPerPixel = 1;        // paths per pixel and frame
		float AdaptiveSamples = 0.0f;     // paths per pixel and frame more, on average, given to the pixels that need them (while the filter works)
		int   AdaptiveMax = 4;            // paths of one pixel, at most
		int   MaxSamples = 2048;          // the progressive image stops here (no GPU work afterwards)
		float RenderScale = 1.0f;         // resolution of the traced image
		float MovingScale = 0.75f;        // ...while something moves (temporal upsampling)
		bool  Denoise = true;             // while the image is not converged
		int   Denoiser = 0;               // 0 = the Lunex filter, 1 = DLSS ray reconstruction (NVIDIA RTX: denoises and upscales; no progressive image)
		int   DlssQuality = 1;            // ray reconstruction: DLAA, Quality, Balanced, Performance, Ultra Performance (traced resolution)
		int   DenoiseGuides = 2;          // what keeps the filter from blurring detail: 0 color only, 1 albedo, 2 albedo + normal
		bool  Progressive = true;         // accumulate while nothing moves
		float ClampIndirect = 12.0f;      // fireflies (0 = off)
		bool  TintedShadows = true;       // light goes straight through glass that throws no caustics (windows; every glass without Caustics)
		float SunAngle = 0.53f;           // angular diameter in degrees: softness of directional shadows
		float LightRadius = 0.03f;        // softness of point / spot shadows (world units)
		bool  InvocationReorder = true;   // NVIDIA SER
		int   ReorderPolicy = 0;          // 0 = measured while running (only where it pays), 1 = always
		bool  SplitPaths = true;          // first surfaces, bounces and what is left to shade in passes of their own
		int   SplitBatch = 0;             // samples per pixel traced at once by the split passes (memory grows with it); 0 = automatic
		bool  SplitSeconds = true;        // the second paths of glass (what it reflects) go on in those passes too
		bool  SplitChain = true;          // ...and the way through clean glass and mirrors, the same for all the samples, is followed once
		bool  SplitJobs = true;           // ...and the light that needs materials is kept instead of chosen again
		bool  SplitOne = true;            // ...and when the general path has few pixels, every sample of them is a thread
		bool  SplitInline = false;        // the first bounce is traced where the surface is shaded: only the paths that go on are written (less memory; faster only where much of the image is sky)
		int   SplitWaves = 3;             // bounces shaded in compute (a ray tracing pass only brings their materials); the rest of the path in a loop
		bool  SplitShare = true;          // samples traced at once share the surface they see
		bool  RefineSlivers = true;       // long thin triangles are cut for the rays (same surface); when a mesh is loaded
		int   RefitLimit = -1;            // structures of skinned meshes: built again when the updates cost more than that (-1), or after so many
		bool  SlowFarPoses = true;           // skinned meshes that look small, or are out of the picture, are not posed every frame
		bool  OpacityMicromaps = true;    // alpha tested surfaces: the opacity goes into the structure (VK_EXT_opacity_micromap)
		bool  SkipStillTlas = true;       // the top level structure is not built again when nothing in it changed
		bool  TraversalProbe = false;     // GPU time of the traversal alone (costs three more rays per pixel)
		int   DebugView = 0;              // see PathTracerDebugViews

		bool  LightTree = true;           // emissive meshes are chosen by power and distance (off: by power alone)
		bool  OneShadowRay = false;       // per vertex: the light chosen by its unshadowed contribution
		// Caustics: photons from the lights to the objects that focus them (glass, polished metal)
		bool  Caustics = true;
		int   CausticPhotons = 150000;    // per frame
		float CausticRadius = 3.0f;       // of the photons on screen, pixels (wider when there are few)
		float CausticLimit = 4.0f;        // light (radiance) of the sky and emissive surfaces that paths find by themselves behind glass

		bool  ReuseDirect = false;        // ReSTIR: diffuse light of emissive meshes and the sky at the visible surfaces, samples of other frames and pixels

		// Radiance cache: paths end in what is already known about a surface
		bool  RadianceCache = true;       // while something moves: a still image converges without it (exact)
		bool  CacheWhenStill = false;
		bool  CacheAuto = true;           // used only where it saves more time than it takes (measured)
		bool  CacheSkipShading = true;    // surfaces found in the cache do not run their material (needs reordering)
		float CacheVoxelPixels = 24.0f;   // size of a cell on screen
		int   CacheMinSamples = 16;       // to trust a cell
		int   CacheHistory = 64;          // samples a cell remembers

		// Parts of the filter that can be switched off to study them
		bool  FilterTemporal = true;      // accumulation over frames
		bool  FilterReproject = true;     // follow the motion (off: same pixel)
		bool  FilterReject = true;        // discard history of other surfaces
		bool  FilterSpatial = true;       // wavelet passes
		bool  FilterVariance = true;      // guided by the variance (off: fixed strength)
		bool  FilterTaa = true;
		bool  FilterDirect = true;        // light of sun, point and spot lights apart from the rest: sharp shadows
		bool  FilterThrough = true;       // behind clean glass and in mirrors the filter works on what is seen there
		int   FilterVersion = 2;          // 1 = the first one, 2 = the same filter with fewer reads
		bool  FilterWide = false;         // 5 x 5 taps per wavelet pass instead of 3 x 3
		int   FilterPasses = 4;
		bool  StrictHistory = true;       // history only of the same object and plane
		bool  AntiLag = true;             // statistical test: drops history when the light changed
		float AntiLagThreshold = 1.5f;    // standard errors
		int   HistoryFrames = 12;         // with one path per pixel (with n: / sqrt(n))
		float FilterDetail = 0.0f;        // how much the filter trusts a long history: the variance of the average is that of a sample / frames^this
		bool  CountRays = false;          // ray statistics (costs a little)
	};

	// Every field by name (project files, experiments)
	#define LNX_PATH_TRACER_FIELDS(X) \
		X(MaxBounces) X(RealtimeBounces) X(SamplesPerPixel) X(AdaptiveSamples) X(AdaptiveMax) X(MaxSamples) X(RenderScale) X(MovingScale) X(Denoise) X(Denoiser) X(DlssQuality) X(DenoiseGuides) X(Progressive) X(ClampIndirect) \
		X(TintedShadows) X(SunAngle) X(LightRadius) X(InvocationReorder) X(ReorderPolicy) X(SkipStillTlas) X(OpacityMicromaps) X(RefitLimit) X(SlowFarPoses) X(RefineSlivers) X(SplitPaths) X(SplitBatch) X(SplitShare) X(SplitSeconds) X(SplitChain) X(SplitJobs) X(SplitOne) X(SplitWaves) X(SplitInline) X(TraversalProbe) X(DebugView) \
		X(FilterTemporal) X(FilterReproject) X(FilterReject) X(FilterSpatial) X(FilterVariance) X(FilterTaa) X(FilterThrough) X(FilterDirect) X(CountRays) X(FilterDetail) \
		X(FilterVersion) X(FilterWide) X(FilterPasses) X(StrictHistory) X(AntiLag) X(AntiLagThreshold) X(HistoryFrames) \
		X(LightTree) X(OneShadowRay) X(ReuseDirect) X(Caustics) X(CausticPhotons) X(CausticRadius) X(CausticLimit) X(RadianceCache) X(CacheWhenStill) X(CacheAuto) X(CacheSkipShading) X(CacheVoxelPixels) X(CacheMinSamples) X(CacheHistory)

	inline bool SetPathTracerField(PathTracerConfig& c, const std::string& name, float value) {
		#define LNX_X(f) if (name == #f) { c.f = static_cast<decltype(c.f)>(value); return true; }
		LNX_PATH_TRACER_FIELDS(LNX_X)
		#undef LNX_X
		return false;
	}

	inline const char* const PathTracerDebugViews[] = { "Off", "Base Color", "Normal", "Roughness / Metallic / Transmission", "Emission", "Barycentrics", "Instances", "Diffuse Light", "Specular Light",
		"Motion", "Depth", "Guide Normal", "History Length", "Variance", "Rejected History", "Noisy Image", "Filtered Diffuse", "Filtered Specular" };

}
