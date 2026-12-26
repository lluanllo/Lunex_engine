#include "stpch.h"
#include "RenderSections.h"

#include "Panels/Settings/SettingsSection.h"
#include "UI/LunexUI.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/Upscaling/UpscalerSupport.h"
#include "RHI/Vulkan/Streamline/FrameGeneration.h"

namespace Lunex::RenderSections {

	namespace {
		constexpr int kDlss = 3, kUpscaler = 4;

		void DrawDlss(PostProcessConfig& pp) {
			using namespace UI;
			PropertyDropdown("Mode##DLSS", pp.DlssQuality, Upscaling::DlssQualityNames, Upscaling::DlssQualityCount, Upscaling::DlssQualityHelp);
			const char* models[] = { "Transformer (sharper)", "CNN (faster)" };
			PropertyDropdown("Model##DLSS", pp.DlssModel, models, 2,
				"The network that rebuilds the image. Transformer (DLSS 4): sharper and steadier detail. CNN (DLSS 3): about half "
				"the cost of the transformer (1.6 ms instead of 2.9 at 3440x1440 on an RTX 4070 laptop), a little softer");
			if (!Upscaling::IsDlssAvailable())
				TextWrapped(Upscaling::GetDlssStatus() + ". The Lunex upscaler takes its place, in the same mode.", TextVariant::Warning);
		}
	}

	void DrawAntiAliasing() {
		using namespace UI;
		PostProcessConfig& pp = PostProcessRenderer::GetConfig();
		if (!Settings::BeginSection("Anti-Aliasing")) return;
		const char* modes[] = { "None", "FXAA", "TAA", "DLSS", "Lunex Upscaler" };
		PropertyDropdown("Method##AA", pp.AntiAliasing, modes, 5,
			"FXAA: smooths the edges of the final image, cheap. TAA: the meshes move a sub-pixel each frame and the frames are blended along the motion (smoother edges, steadier detail). "
			"DLSS: NVIDIA's AI upscaler (RTX GPUs): temporal like TAA, and can draw the scene at a lower resolution and rebuild it. "
			"Lunex Upscaler: the same idea on any card, without AI: a little softer than DLSS. Raster on Vulkan; the path tracer accumulates its own samples");
		if (pp.AntiAliasing == 2)
			PropertySlider("Blend##TAA", pp.TemporalBlend, 0.02f, 0.5f, "%.2f", "Weight of each new frame (lower: smoother, more trails behind moving things)");
		if (pp.AntiAliasing == kDlss) DrawDlss(pp);
		if (pp.AntiAliasing == kUpscaler)
			PropertyDropdown("Mode##Upscaler", pp.DlssQuality, Upscaling::UpscalerQualityNames, Upscaling::DlssQualityCount,
				"Resolution the scene is drawn at before the image is rebuilt at the viewport's: Quality 67%, Balanced 58%, Performance 50%, Ultra Performance 33% of each side. Lower is faster and softer");
		const char* generation[] = { "Off", "On", "Off, the game turns it on" };
		PropertyDropdown("Frame Generation##DLSSG", pp.FrameGeneration, generation, 3,
			"DLSS Frame Generation: NVIDIA's AI draws a frame between every two the engine renders, so about twice the frames reach the "
			"screen (latency stays close to the rendered rate thanks to Reflex). Compiled games only (Compile Project), on Vulkan, with a "
			"GeForce RTX 40 or newer and hardware-accelerated GPU scheduling on in Windows. Works with the rasterizer and the path tracer. "
			"'Off, the game turns it on': ready but off at the start; a script or blueprint switches it (settings.SetFrameGeneration(true))");
		if (pp.FrameGeneration != 0 && !RHI::Vk::FrameGeneration::IsBuilt())
			TextWrapped("This engine was built without NVIDIA Streamline (run scripts/Streamline.py and rebuild): games start without frame generation.", TextVariant::Warning);
		Settings::EndSection();
	}

}
