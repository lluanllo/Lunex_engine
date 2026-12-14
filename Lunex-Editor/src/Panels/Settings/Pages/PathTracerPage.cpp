#include "stpch.h"
#include "PathTracerPage.h"

#include "Panels/Settings/SettingsSection.h"
#include "UI/LunexUI.h"

#include "Renderer/Pipeline/RenderPipeline.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/Upscaling/UpscalerSupport.h"

namespace Lunex {

	namespace {
		constexpr int kDenoiserDlss = 1;

		// Which denoiser, and what it needs
		void DrawDenoiser(PathTracerConfig& pt) {
			using namespace UI;
			const char* denoisers[] = { "Lunex Filter", "DLSS Ray Reconstruction" };
			PropertyDropdown("Denoiser", pt.Denoiser, denoisers, 2,
				"Lunex Filter: temporal and wavelet filter of the light, then the progressive image while nothing moves. "
				"DLSS Ray Reconstruction: NVIDIA's AI denoiser and upscaler (RTX GPUs): traces fewer pixels and rebuilds the image; it keeps refining while nothing moves");
			if (pt.Denoiser == kDenoiserDlss) {
				PropertyDropdown("Mode##RR", pt.DlssQuality, Upscaling::DlssQualityNames, Upscaling::DlssQualityCount, Upscaling::DlssQualityHelp);
				if (!Upscaling::IsRayReconstructionAvailable())
					TextWrapped(Upscaling::GetRayReconstructionStatus() + ". The Lunex filter is used.", TextVariant::Warning);
				return;
			}
			const char* guides[] = { "Color Only", "Albedo", "Albedo + Normal" };
			PropertyDropdown("Denoise Guides", pt.DenoiseGuides, guides, 3,
				"What keeps the filter from blurring detail. Albedo: textures stay sharp (the light is filtered without them). Normal: edges between faces stay sharp");
		}
	}

	void PathTracerPage::Draw(const SettingsContext&) {
		using namespace UI;
		if (RenderPipelineRegistry::GetRequested() != RenderEngineType::PathTracer) {
			TextWrapped("The render engine is not the Path Tracer: these options apply when it is (Render > Render Engine).", TextVariant::Muted);
			AddSpacing(SpacingValues::SM);
		}

		{
			auto& pt = PostProcessRenderer::GetConfig().PathTracer;
			if (Settings::BeginSection("Light Paths")) {
				PropertyInt("Max Bounces", pt.MaxBounces, 0.1f, 1, 32, "How many times light bounces (1 = direct light only)");
				PropertyInt("Real-time Bounces", pt.RealtimeBounces, 0.1f, 1, 32, "Limit of the bounces of every image that is not accumulated (while something moves, or always with Progressive off)");
				PropertyFloat("Adaptive Samples", pt.AdaptiveSamples, 0.01f, 0.0f, 2.0f, "More paths per pixel, on average, for the pixels with short or noisy history (experimental, while moving)");
				PropertyInt("Samples per Frame", pt.SamplesPerPixel, 0.1f, 1, 16, "Paths per pixel and frame: less noise while moving, slower");
				// (with ray reconstruction its mode sets the resolution)
				const bool dlss = pt.Denoise && pt.Denoiser == kDenoiserDlss && Upscaling::IsRayReconstructionAvailable();
				if (!dlss) {
					PropertySlider("Render Scale", pt.RenderScale, 0.25f, 1.0f, "%.2f", "Resolution of the traced image");
					PropertySlider("Moving Scale", pt.MovingScale, 0.25f, 1.0f, "%.2f", "Resolution while something moves: the temporal upsampling fills the rest");
				}
				PropertyCheckbox("Denoise", pt.Denoise, "Filters the image while it is noisy (moving camera, animated scenes)");
				if (pt.Denoise) DrawDenoiser(pt);
				PropertyCheckbox("Progressive", pt.Progressive, dlss ? "While nothing moves the frames go on to the denoiser, then the tracing stops"
					: "While nothing moves the samples add up until the image is exact");
				if (pt.Progressive) PropertyInt("Max Samples", pt.MaxSamples, 8.0f, 16, 65536, "The image is finished with this many samples per pixel");
				Settings::EndSection();
			}
			if (Settings::BeginSection("Radiance Cache")) {
				PropertyCheckbox("Enabled##cache", pt.RadianceCache, "Paths end in the light already known for a surface: a fraction of the cost and any number of bounces, with a small error");
				if (pt.RadianceCache) {
					PropertyCheckbox("Also When Still", pt.CacheWhenStill, "Off: a still image converges without the cache, exactly");
					PropertySlider("Cell Size", pt.CacheVoxelPixels, 4.0f, 96.0f, "%.0f px", "Size of the cells on screen");
					PropertyInt("Min Samples", pt.CacheMinSamples, 0.5f, 1, 512, "Samples a cell needs before paths end in it");
					PropertyInt("History##cache", pt.CacheHistory, 2.0f, 16, 4096, "Samples a cell remembers: shorter reacts faster");
				}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Light")) {
				PropertyCheckbox("Reuse Light Samples", pt.ReuseDirect, "Experimental (ReSTIR): light of emissive surfaces and the sky with the good samples of other frames and pixels. Less noise with many of them, some lag");
				PropertyCheckbox("One Shadow Ray", pt.OneShadowRay, "Per surface: the light chosen by what it would give. Cheaper with many kinds of light, more noise");
				PropertySlider("Sun Size", pt.SunAngle, 0.0f, 10.0f, "%.2f deg", "Angular size of directional lights: softness of their shadows");
				PropertySlider("Light Radius", pt.LightRadius, 0.0f, 1.0f, "%.3f", "Size of point and spot lights: softness of their shadows");
				PropertyFloat("Clamp Indirect", pt.ClampIndirect, 0.1f, 0.0f, 1000.0f, "Limits very bright bounced samples (fireflies). 0 = no limit");
				PropertyCheckbox("Tinted Glass Shadows", pt.TintedShadows, "Light goes straight through windows and other thin glass, colored by it (through every glass when the caustics are off)");
				Settings::EndSection();
			}
			if (Settings::BeginSection("Caustics")) {
				PropertyCheckbox("Enabled##caustics", pt.Caustics, "Light focused by glass and polished metal: photons from the lights");
				if (pt.Caustics) {
					PropertyInt("Photons", pt.CausticPhotons, 1000.0f, 1000, 2000000, "Per frame: more, sharper and cleaner");
					PropertySlider("Radius##caustics", pt.CausticRadius, 0.5f, 16.0f, "%.1f px", "Sharpness on screen (wider when the photons are few). A still image sharpens by itself");
					PropertySlider("Brightness Limit", pt.CausticLimit, 0.1f, 50.0f, "%.1f", "Sky and emissive surfaces brighter than this reach through glass as photons, the rest as ordinary paths");
				}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Acceleration")) {
				PropertyCheckbox("Split Paths", pt.SplitPaths, "First surfaces, bounces and what is left to shade in passes of their own. The image is the same");
				PropertyCheckbox("Light Tree", pt.LightTree, "Emissive meshes are chosen by power and distance: less noise with lamps in many rooms");
				PropertyCheckbox("Opacity Micromaps", pt.OpacityMicromaps, "Alpha tested surfaces: the opacity goes into the structure the rays go through (restart to remove them)");
				PropertyCheckbox("Refine Thin Triangles", pt.RefineSlivers, "Long thin triangles are cut for the rays, the surface is the same (meshes loaded from now on)");
				PropertyCheckbox("Measure Traversal", pt.TraversalProbe, "GPU time of the rays alone, in benchmarks (costs three more rays per pixel)");
				Settings::EndSection();
			}
			if (Settings::BeginSection("Debug")) {
				std::vector<std::string> views(std::begin(PathTracerDebugViews), std::end(PathTracerDebugViews));
				PropertyDropdown("View", pt.DebugView, views, "Shows one part of the traced image");
				PropertyCheckbox("Temporal Accumulation", pt.FilterTemporal, "Parts of the filter, to see what each one does");
				PropertyCheckbox("Reprojection", pt.FilterReproject, "Follow the motion of surfaces and camera");
				PropertyCheckbox("History Rejection", pt.FilterReject, "Discard the history of other surfaces");
				PropertyCheckbox("Separate Direct Light", pt.FilterDirect, "Sun, point and spot lights apart from the rest, with a short filter: sharp shadows in motion");
				PropertyCheckbox("Filter Behind Glass", pt.FilterThrough, "The filter works on what clean glass and mirrors show");
				PropertyCheckbox("Strict History", pt.StrictHistory, "History only of the same object, on the same plane");
				PropertyCheckbox("Anti-Lag", pt.AntiLag, "Drops the history where the light has changed (moving shadows, moving lights)");
				PropertyInt("History Frames", pt.HistoryFrames, 0.2f, 1, 128, "Longest history while something moves");
				PropertyCheckbox("Spatial Filter", pt.FilterSpatial, "Wavelet passes");
				PropertyCheckbox("Variance Guidance", pt.FilterVariance, "Filter only what is noisy");
				PropertyCheckbox("TAA", pt.FilterTaa, "Temporal anti-aliasing of the final image");
				PropertyCheckbox("Count Rays", pt.CountRays, "Ray statistics below (costs a little)");
				PropertyCheckbox("Invocation Reordering", pt.InvocationReorder, "Groups rays by material before shading (NVIDIA RTX 40 and newer)");
				const std::string status = RenderPipelineRegistry::Get(RenderEngineType::PathTracer)->GetStatus();
				if (!status.empty()) TextWrapped(status.c_str(), TextVariant::Muted);
				Settings::EndSection();
			}
		}

	}

}
