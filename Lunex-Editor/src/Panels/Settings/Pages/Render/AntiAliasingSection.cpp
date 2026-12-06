#include "stpch.h"
#include "RenderSections.h"

#include "Panels/Settings/SettingsSection.h"
#include "UI/LunexUI.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"

namespace Lunex::RenderSections {

	void DrawAntiAliasing() {
		using namespace UI;
		PostProcessConfig& pp = PostProcessRenderer::GetConfig();
		if (!Settings::BeginSection("Anti-Aliasing")) return;
		const char* modes[] = { "None", "FXAA", "TAA" };
		PropertyDropdown("Method##AA", pp.AntiAliasing, modes, 3,
			"FXAA: smooths the edges of the final image, cheap. TAA: the meshes move a sub-pixel each frame and the frames are blended along the motion (smoother edges, steadier detail). Raster on Vulkan; the path tracer accumulates its own samples");
		if (pp.AntiAliasing == 2)
			PropertySlider("Blend##TAA", pp.TemporalBlend, 0.02f, 0.5f, "%.2f", "Weight of each new frame (lower: smoother, more trails behind moving things)");
		Settings::EndSection();
	}

}
