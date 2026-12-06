#include "stpch.h"
#include "RasterPage.h"

#include "Panels/Settings/SettingsSection.h"
#include "Raster/RasterSections.h"
#include "UI/LunexUI.h"

#include "Rendering/RenderSystem.h"

namespace Lunex {

	void RasterPage::Draw(const SettingsContext&) {
		using namespace UI;
		auto& config = RenderSystem::GetConfig();
		if (Settings::BeginSection("Ambient Occlusion", false)) {
			PropertyCheckbox("Enable SSAO", config.EnableSSAO, "Screen-Space Ambient Occlusion");
			Settings::EndSection();
		}

		RasterSections::DrawEffects();
		RasterSections::DrawShadows();
	}

}
