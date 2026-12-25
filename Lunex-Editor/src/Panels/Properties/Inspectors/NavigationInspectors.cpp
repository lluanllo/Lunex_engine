#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/Controls/ValueSlider.h"
#include "Physics/PhysicsLayers.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/NavigationSystem.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <filesystem>

// Navigation: the volume of the mesh (and its Bake), modifiers, links, obstacles, agents and perception

namespace Lunex::Inspectors {

	namespace {
		std::string s_LastBake;   // what the last Bake said

		// The layers that hide things, as a list of checkboxes in a combo
		void PropertyLayerMask(const char* label, uint32_t& mask, const char* tooltip) {
			int count = 0;
			for (int i = 0; i < PhysicsLayers::kCount; i++) if (mask & (1u << i)) count++;
			std::string preview = mask == 0xffffffffu ? "Everything" : mask == 0 ? "Nothing" : std::to_string(count) + " layers";
			ImGui::PushID(label);
			UI::BeginPropertyRow(label, tooltip);
			ImGui::SetNextItemWidth(-1.0f);
			if (ImGui::BeginCombo("##mask", preview.c_str())) {
				if (ImGui::Selectable("Everything")) mask = 0xffffffffu;
				if (ImGui::Selectable("Nothing")) mask = 0;
				ImGui::Separator();
				for (int i = 0; i < PhysicsLayers::kCount; i++) {
					if (PhysicsLayers::Get().Names[i].empty() && i != 0) continue;
					bool on = (mask & (1u << i)) != 0;
					if (UI::Checkbox(PhysicsLayers::Name(i).c_str(), &on)) mask = on ? (mask | (1u << i)) : (mask & ~(1u << i));
				}
				ImGui::EndCombo();
			}
			UI::EndPropertyRow();
			ImGui::PopID();
		}
	}

	void DrawNavMeshVolume(Entity entity, InspectorContext& context) {
		using namespace UI;
		(void)context;
		ComponentDrawer::Draw<NavMeshVolumeComponent>("Nav Mesh Volume", entity, [entity](auto& c) mutable {
			Scene* scene = entity.GetScene();
			NavigationSystem* nav = scene ? NavigationSystem::Of(*scene) : nullptr;
			Navigation::NavMesh* mesh = nav ? nav->GetNavMesh() : nullptr;

			ComponentDrawer::BeginIndent();
			PropertyVec3("Size", c.Size, 0.05f, "The box where the mesh is made, times the scale of the entity");
			if (mesh) TextWrapped(std::to_string(mesh->GetTileCount()) + " tiles, " + std::to_string(mesh->GetPolygonCount()) + " polygons", TextVariant::Muted);
			else TextWrapped(c.Baked.empty() ? "Not baked: the game makes it when it starts (slower)." : "The baked file is missing: Bake again.", TextVariant::Muted);
			if (ButtonBlock("Bake", ButtonVariant::Primary)) {
				if (c.Baked.empty()) c.Baked = "Navigation/NavMesh_" + std::to_string(static_cast<uint64_t>(entity.GetUUID())) + ".lunav";
				const std::string path = Project::ResolveAssetPath(c.Baked).string();
				if (nav) {
					const auto stats = nav->Build(path);
					s_LastBake = stats.Error.empty()
						? "Baked: " + std::to_string(stats.Tiles) + " tiles, " + std::to_string(stats.Polygons) + " polygons in " + std::to_string(static_cast<int>(stats.Milliseconds)) + " ms"
						: "Could not bake: " + stats.Error;
				}
			}
			if (!c.Baked.empty()) {
				PropertyText("Baked", c.Baked);
				if (ButtonBlock("Clear")) {
					std::error_code ec;
					std::filesystem::remove(Project::ResolveAssetPath(c.Baked), ec);
					c.Baked.clear();
					if (nav) nav->ForgetMesh();
					s_LastBake.clear();
				}
			}
			if (!s_LastBake.empty()) TextWrapped(s_LastBake, TextVariant::Muted);
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Agent");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Radius", c.AgentRadius, 0.01f, 0.0f, 10.0f, "It keeps this far from walls");
			PropertyFloat("Height", c.AgentHeight, 0.01f, 0.1f, 20.0f, "It does not go under what is lower");
			PropertyFloat("Max Climb", c.MaxClimb, 0.01f, 0.0f, 10.0f, "Highest step it walks up");
			PropertySlider("Max Slope", c.MaxSlope, 0.0f, 89.0f, "%.0f deg");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Detail");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Cell Size", c.CellSize, 0.005f, 0.02f, 2.0f, "Smaller: closer to the walls and slower to make");
			PropertyFloat("Cell Height", c.CellHeight, 0.005f, 0.01f, 2.0f);
			PropertyInt("Tile Size", c.TileSize, 1.0f, 16, 256, "Cells. Obstacles make again the tiles they touch");
			PropertyFloat("Min Region Area", c.MinRegionArea, 0.1f, 0.0f, 1000.0f, "Square meters: smaller islands are dropped");
			ComponentDrawer::EndIndent();
		});
	}

	void DrawNavModifier(Entity entity, InspectorContext& context) {
		using namespace UI;
		(void)context;
		ComponentDrawer::Draw<NavModifierComponent>("Nav Modifier", entity, [](auto& c) {
			ComponentDrawer::BeginIndent();
			PropertyVec3("Size", c.Size, 0.05f, "Times the scale of the entity");
			PropertyCheckbox("Walkable", c.Walkable, "Off: a hole in the mesh");
			if (c.Walkable) PropertyFloat("Cost", c.Cost, 0.05f, 0.01f, 1000.0f, "Times the cost of a normal meter: the agents go around it when it is cheaper");
			TextWrapped("Bake the mesh again to see the change.", TextVariant::Muted);
			ComponentDrawer::EndIndent();
		});
	}

	void DrawNavLink(Entity entity, InspectorContext& context) {
		using namespace UI;
		(void)context;
		ComponentDrawer::Draw<NavLinkComponent>("Nav Link", entity, [](auto& c) {
			ComponentDrawer::BeginIndent();
			PropertyVec3("Start", c.Start, 0.05f, "From the entity");
			PropertyVec3("End", c.End, 0.05f, "From the entity");
			PropertyCheckbox("Both Ways", c.BothWays);
			PropertyFloat("Radius", c.Radius, 0.01f, 0.05f, 10.0f, "How close to its ends the mesh must be");
			PropertyFloat("Jump Height", c.JumpHeight, 0.01f, 0.0f, 20.0f, "The arc of the agents that cross it");
			ComponentDrawer::EndIndent();
		});
	}

	void DrawNavObstacle(Entity entity, InspectorContext& context) {
		using namespace UI;
		(void)context;
		ComponentDrawer::Draw<NavObstacleComponent>("Nav Obstacle", entity, [](auto& c) {
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Enabled", c.Enabled);
			PropertyVec3("Size", c.Size, 0.05f, "Times the scale of the entity");
			PropertyFloat("Still Time", c.StillTime, 0.01f, 0.0f, 10.0f, "Seconds without moving before its hole follows it");
			ComponentDrawer::EndIndent();
		});
	}

	void DrawNavAgent(Entity entity, InspectorContext& context) {
		using namespace UI;
		(void)context;
		ComponentDrawer::Draw<NavAgentComponent>("Nav Agent", entity, [](auto& c) {
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Enabled", c.Enabled, "Off: it is not moved, and the other agents do not see it");
			PropertyFloat("Speed", c.Speed, 0.05f, 0.0f, 100.0f, "Meters per second. 0: the one of the Character Controller");
			PropertyFloat("Acceleration", c.Acceleration, 0.1f, 0.1f, 1000.0f);
			PropertyFloat("Stop Distance", c.StopDistance, 0.01f, 0.0f, 100.0f, "Close enough to the target");
			PropertyFloat("Radius", c.Radius, 0.01f, 0.0f, 10.0f, "0: the one of the mesh");
			PropertyFloat("Height", c.Height, 0.01f, 0.0f, 20.0f, "0: the one of the mesh");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Others");
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Avoid Others", c.AvoidOthers, "Steers around the other agents");
			if (c.AvoidOthers) {
				PropertyInt("Avoidance Quality", c.AvoidanceQuality, 0.05f, 0, 3, "0 low .. 3 high (more work)");
				PropertyFloat("Separation", c.Separation, 0.05f, 0.0f, 20.0f, "Keeps away from the others even when they stand");
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Looks");
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Face Movement", c.FaceMovement, "Turns towards where it walks");
			if (c.FaceMovement) PropertyFloat("Turn Speed", c.TurnSpeed, 5.0f, 0.0f, 3600.0f, "Degrees per second");
			PropertyText("Animator Speed", c.AnimatorSpeed);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Parameter of the animation graph that gets its speed (optional)");
			ComponentDrawer::EndIndent();
		});
	}

	void DrawPerception(Entity entity, InspectorContext& context) {
		using namespace UI;
		(void)context;
		ComponentDrawer::Draw<PerceptionComponent>("Perception", entity, [](auto& c) {
			ComponentDrawer::BeginIndent();
			PropertyText("Detects", c.Detects);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Gameplay tags of what it perceives, separated by commas");
			PropertyFloat("Memory", c.Memory, 0.1f, 0.0f, 3600.0f, "Seconds it remembers what it does not perceive any more");
			PropertyFloat("Every", c.Every, 0.01f, 0.0f, 10.0f, "Seconds between two looks");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Sight");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Range", c.SightRange, 0.1f, 0.0f, 10000.0f, "Meters. 0: it does not see");
			PropertySlider("Angle", c.SightAngle, 1.0f, 360.0f, "%.0f deg", "The whole cone");
			PropertyVec3("Eyes", c.Eyes, 0.01f, "From the entity");
			PropertyLayerMask("Hidden By", c.Blockers, "Physics layers that it cannot see through");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Hearing");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Range", c.HearingRange, 0.1f, 0.0f, 10000.0f, "Meters for a noise of loudness 1. 0: it does not hear");
			ComponentDrawer::EndIndent();
		});
	}

}
