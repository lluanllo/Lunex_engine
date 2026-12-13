#include "stpch.h"
#include "RenderSections.h"

#include "Panels/Settings/SettingsSection.h"
#include "UI/LunexUI.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/Upscaling/UpscalerSupport.h"

namespace Lunex::RenderSections {

	namespace {
		constexpr int kDlss = 3;

		void DrawDlss(PostProcessConfig& pp) {
			using namespace UI;
			PropertyDropdown("Mode##DLSS", pp.DlssQuality, Upscaling::DlssQualityNames, Upscaling::DlssQualityCount, Upscaling::DlssQualityHelp);
			const char* models[] = { "Transformer (sharper)", "CNN (faster)" };
			PropertyDropdown("Model##DLSS", pp.DlssModel, models, 2,
				"The network that rebuilds the image. Transformer (DLSS 4): sharper and steadier detail. CNN (DLSS 3): about half "
				"the cost of the transformer (1.6 ms instead of 2.9 at 3440x1440 on an RTX 4070 laptop), a little softer");
			if (!Upscaling::IsDlssAvailable())
				TextWrapped(Upscaling::GetDlssStatus() + ". The image is shown without anti-aliasing.", TextVariant::Warning);
		}
	}

	void DrawAntiAliasing() {
		using namespace UI;
		PostProcessConfig& pp = PostProcessRenderer::GetConfig();
		if (!Settings::BeginSection("Anti-Aliasing")) return;
		const char* modes[] = { "None", "FXAA", "TAA", "DLSS" };
		PropertyDropdown("Method##AA", pp.AntiAliasing, modes, 4,
			"FXAA: smooths the edges of the final image, cheap. TAA: the meshes move a sub-pixel each frame and the frames are blended along the motion (smoother edges, steadier detail). "
			"DLSS: NVIDIA's AI upscaler (RTX GPUs): temporal like TAA, and can draw the scene at a lower resolution and rebuild it. Raster on Vulkan; the path tracer accumulates its own samples");
		if (pp.AntiAliasing == 2)
			PropertySlider("Blend##TAA", pp.TemporalBlend, 0.02f, 0.5f, "%.2f", "Weight of each new frame (lower: smoother, more trails behind moving things)");
		if (pp.AntiAliasing == kDlss) DrawDlss(pp);
		Settings::EndSection();
	}

}
