#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/UIText.h"
#include "Editor/Sculpt/SculptSession.h"
#include "Editor/Sculpt/TerrainActions.h"
#include "Scene/Components.h"
#include "Terrain/TerrainPresets.h"

#include <imgui.h>

#include <algorithm>
#include <string>

// Terrain: size and resolution of the heightfield, Sculpt mode, landscape presets (geometry nodes)

namespace Lunex::Inspectors {

	namespace {
		constexpr uint32_t kResolutions[] = { 65, 129, 257, 513, 1025, 2049 };

		void DrawGrid(TerrainComponent& terrain, Entity entity) {
			using namespace UI;
			Terrain::Heightfield& heights = terrain.Heights;
			float size = heights.GetSize();
			if (PropertyFloat("Size", size, 0.5f, 1.0f, 100000.0f, "Side of the terrain, in units of the entity")) heights.SetSize(size);

			std::vector<std::string> options;
			int selected = 0;
			for (int i = 0; i < static_cast<int>(std::size(kResolutions)); i++) {
				const uint32_t r = kResolutions[i];
				options.push_back(std::to_string(r) + " x " + std::to_string(r));
				if (r <= heights.GetResolution()) selected = i;
			}
			if (PropertyDropdown("Resolution", selected, options, "Samples per side (the heights are resampled). More: finer sculpting, heavier mesh"))
				TerrainActions::SetResolution(entity, kResolutions[selected]);

			const glm::vec2 range = heights.GetHeightRange();
			const size_t triangles = static_cast<size_t>(heights.GetResolution() - 1) * (heights.GetResolution() - 1) * 2;
			char info[128];
			snprintf(info, sizeof(info), "%.2f m between samples, heights %.1f to %.1f, %zu triangles", heights.GetSpacing(), range.x, range.y, triangles);
			TextWrapped(info, TextVariant::Muted);
			if (Button("Flatten All", ButtonVariant::Default, ButtonSize::Small)) heights.Fill(0.0f);
		}

		void DrawPresets(Entity entity) {
			using namespace UI;
			ComponentDrawer::DrawSectionHeader("", "Landscape");
			TextWrapped("A preset's geometry nodes shape the terrain on top of what is sculpted: height, size, seed, subdivisions, decimation, triangles.", TextVariant::Muted);
			static int choice = 0;
			const auto& presets = Terrain::Presets::All();
			std::vector<std::string> names;
			for (const auto& p : presets) names.push_back(p.Name);
			choice = std::clamp(choice, 0, static_cast<int>(names.size()) - 1);
			PropertyDropdown("Preset", choice, names, presets[choice].Description);
			if (ButtonBlock("Use Preset", ButtonVariant::Primary)) TerrainActions::ApplyPreset(entity, names[choice]);

			if (entity.HasComponent<GeometryNodesComponent>()) {
				const bool ready = static_cast<bool>(entity.GetComponent<GeometryNodesComponent>().State.Result);
				if (!ready) ImGui::BeginDisabled();
				if (ButtonBlock("Apply Nodes")) TerrainActions::ApplyNodes(entity);
				if (!ready) ImGui::EndDisabled();
				if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
					ImGui::SetTooltip("The surface of the nodes becomes the heights (and the nodes go away), so it can be sculpted");
			}
		}
	}

	void DrawTerrain(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<TerrainComponent>("Terrain", entity, [entity](auto& terrain) mutable {
			ComponentDrawer::BeginIndent();
			SculptSession& session = SculptSession::Get();
			if (session.IsSculpting()) {
				if (ButtonBlock("Back to Object Mode")) session.SetMode(InteractionMode::Object, entity);
			}
			else if (ButtonBlock("Sculpt", ButtonVariant::Primary)) session.SetMode(InteractionMode::Sculpt, entity);
			DrawGrid(terrain, entity);
			DrawPresets(entity);
			ComponentDrawer::EndIndent();
		});
	}

}
