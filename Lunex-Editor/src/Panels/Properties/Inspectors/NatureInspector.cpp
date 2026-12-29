#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Nature/Grown.h"
#include "Nature/NatureAsset.h"
#include "Panels/Nature/NaturePanel.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

// Nature: its file, and which one of its kind it is

namespace Lunex::Inspectors {

	void DrawNature(Entity entity, InspectorContext& context) {
		using namespace UI;
		(void)context;
		ComponentDrawer::Draw<NatureComponent>("Nature", entity, [entity](auto& c) mutable {
			ComponentDrawer::BeginIndent();
			PropertyAssetPath("Recipe", c.Recipe, { Nature::kAssetExtension });
			PropertyInt("Variation", c.Variation, 0.05f, 0, 9999, "Another one of its kind. Those with the same number share their mesh: a forest needs few");
			PropertySlider("Wind", c.Wind, 0.0f, 3.0f, "%.2f", "How much the air moves it. There is always a breeze; a Force Field of wind gives it more");
			if (c.Missing) TextWrapped("There is no such file.", TextVariant::Muted);
			if (!c.Recipe.empty() && !c.Missing) {
				if (ButtonBlock("Edit In Nature", ButtonVariant::Primary)) NaturePanel::Open(Project::ResolveAssetPath(c.Recipe));
			}
			else if (ButtonBlock("Create Nature", ButtonVariant::Primary)) {
				const auto path = NaturePanel::CreateIn(Project::GetActiveAssetDirectory() / "Nature");
				if (!path.empty()) { c.Recipe = StoredAssetPath(path); NaturePanel::Open(path); }
			}
			if (c.Shown) ImGui::TextDisabled("%zu triangles", c.Shown->Triangles);
			else if (!c.Recipe.empty() && !c.Missing) ImGui::TextDisabled("Growing...");
			ComponentDrawer::EndIndent();
		});
	}

}
