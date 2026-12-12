#include "stpch.h"
#include "RasterPage.h"

#include "Panels/Settings/SettingsSection.h"
#include "Raster/RasterSections.h"
#include "UI/LunexUI.h"

namespace Lunex {

	void RasterPage::Draw(const SettingsContext&) {
		using namespace UI;
		RasterSections::DrawEffects();
		RasterSections::DrawShadows();
	}

}
