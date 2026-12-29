#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Editor/Entities/PostProcessLooks.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Scene/Components.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PickerMenu.h"
#include "UI/Controls/PostProcessValueUI.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Icons/Icons.h"
#include "UI/LunexUI.h"

#include <imgui.h>

// Post Process Zone: the image settings of a place

namespace Lunex::Inspectors {

	namespace {
		void AddMenu(PostProcessZoneComponent& zone) {
			using namespace UI;
			if (ImGui::Button("+ Change a Setting", ImVec2(-FLT_MIN, 0.0f))) ImGui::OpenPopup("##postsettings");
			if (!PickerMenu::Begin("##postsettings")) return;
			std::vector<PickerItem> items;
			const ImU32 color = Colors::Primary().ToImU32();
			for (const PostProcessLooks::Look& look : PostProcessLooks::All())
				items.push_back({ "Looks", look.Name, look.Help, Icon::Palette, color, [&zone, &look] { for (const PostProcessOverride& v : look.Values) zone.Set(v.Name, v.Value); } });
			for (const PostProcessField& f : PostProcessZones::Fields()) {
				const bool has = std::any_of(zone.Values.begin(), zone.Values.end(), [&](const PostProcessOverride& v) { return v.Name == f.Name; });
				if (has) continue;
				// (it starts as the project has it; an effect, turned the other way: that is why it is added)
				items.push_back({ f.Group, f.Label, f.Help, Icon::Settings, color, [&zone, &f] {
					glm::vec3 value = f.Read(PostProcessRenderer::GetConfig());
					if (f.Kind == PostProcessField::Type::Switch) value = glm::vec3(value.x > 0.5f ? 0.0f : 1.0f);
					zone.Set(f.Name, value);
				} });
			}
			PickerMenu::Draw("PostProcessSetting", "Which setting?", items);
			PickerMenu::End();
		}
	}

	void DrawPostProcessZone(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<PostProcessZoneComponent>("Post Process Zone", entity, [&](PostProcessZoneComponent& zone) {
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Enabled", zone.Enabled);
			PropertyEnum("Area", zone.Area, { "Everywhere", "Box", "Sphere" }, "Where the camera has to be. Its size is the scale of the entity");
			if (zone.Area != PostProcessZones::Area::Everywhere)
				PropertyFloat("Fade Distance", zone.FadeDistance, 0.05f, 0.0f, 1000.0f, "Metres out of its edge where it comes in little by little");
			PropertySlider("Weight", zone.Weight, 0.0f, 1.0f, "%.2f", "How much of it the image takes. Scripts, blueprints and cinematics move it");
			PropertyInt("Priority", zone.Priority, 0.1f, -100, 100, "Where several zones meet, the higher goes over the others");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Settings It Changes");
			ComponentDrawer::BeginIndent();
			if (zone.Values.empty()) TextWrapped("None yet: the image is that of the project. Add a look, or the settings one by one.", TextVariant::Muted);
			int gone = -1;
			for (size_t i = 0; i < zone.Values.size(); i++) {
				PostProcessOverride& v = zone.Values[i];
				const PostProcessField* f = PostProcessZones::Find(v.Name);
				ImGui::PushID(v.Name.c_str());
				BeginPropertyRow(f ? f->Label : v.Name, f ? f->Help : "This version of the engine does not have it");
				if (RemoveButton("Back to that of the project")) gone = static_cast<int>(i);
				if (f) { ImGui::SameLine(0.0f, 4.0f); PostProcessValue(*f, v.Value); }
				EndPropertyRow();
				ImGui::PopID();
			}
			if (gone >= 0) zone.Values.erase(zone.Values.begin() + gone);
			AddMenu(zone);
			ComponentDrawer::EndIndent();
		});
	}

}
