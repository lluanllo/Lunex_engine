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
			const char* qualities[] = { "DLAA (full resolution)", "Quality", "Balanced", "Performance", "Ultra Performance" };
			PropertyDropdown("Mode##DLSS", pp.DlssQuality, qualities, 5,
				"Resolution the scene is drawn at before DLSS rebuilds it at the viewport's: DLAA keeps the full resolution (anti-aliasing only), "
				"Quality ~67%, Balanced ~58%, Performance 50%, Ultra Performance ~33% of each side");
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
