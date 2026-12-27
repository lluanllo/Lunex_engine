#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Controls/UIText.h"
#include "UI/Controls/ValueSlider.h"
#include "Editor/Sculpt/SculptSession.h"
#include "Editor/Sculpt/TerrainActions.h"
#include "Scene/Components.h"
#include "Terrain/TerrainPresets.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <string>

// Terrain: size and resolution of the heightfield, Sculpt mode with all that a brush can be told (ready-made brushes,
// symmetry, mask, layers, the whole ground at once), landscape presets (geometry nodes)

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
			PropertyFloat("Craters", terrain.Craters, 0.01f, 0.0f, 2.0f, "How deep explosions dig in it while the game runs. 0: they do not. It needs a Rigidbody and a Mesh Collider for things to fall in");
			if (Button("Flatten All", ButtonVariant::Default, ButtonSize::Small)) { terrain.Layers.Clear(); heights.Fill(0.0f); }
		}

		// Buttons of the same width, `across` in a row. Returns the one pressed, -1 none
		int Row(std::initializer_list<const char*> names, int across, int on = -1) {
			using namespace UI;
			const float width = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * static_cast<float>(across - 1)) / static_cast<float>(across);
			int pressed = -1, i = 0;
			for (const char* name : names) {
				if (i % across) SameLine();
				if (Button(name, i == on ? ButtonVariant::Primary : ButtonVariant::Default, ButtonSize::Small, { width, 0.0f })) pressed = i;
				i++;
			}
			return pressed;
		}
		void Tip(const char* text) { if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", text); }

		void DrawBrush(SculptSession& session, float terrainSize) {
			using namespace UI;
			ComponentDrawer::DrawSectionHeader("", "Brushes");
			const auto& presets = Terrain::Brushes::Presets();
			const float width = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 3.0f) / 4.0f;
			for (int i = 0; i < static_cast<int>(presets.size()); i++) {
				if (i % 4) SameLine();
				if (Button(presets[static_cast<size_t>(i)].Name, i == session.GetPreset() ? ButtonVariant::Primary : ButtonVariant::Default, ButtonSize::Small, { width, 0.0f })) session.UsePreset(i, terrainSize);
				Tip(presets[static_cast<size_t>(i)].Description);
			}
			Terrain::BrushSettings& brush = session.GetBrush();
			TextStyled(Terrain::Brushes::Info(brush.Type).Description, TextVariant::Muted);
			if (Terrain::Brushes::Info(brush.Type).Stroke == Terrain::StrokeKind::Path) {
				PropertySlider("Spacing", brush.Spacing, 0.02f, 1.0f, "%.2f", "Distance between dabs, as a fraction of the radius");
				PropertyCheckbox("Steady Stroke", session.Steady, "The brush follows the mouse on a string: long, calm lines");
				if (session.Steady) PropertySlider("String", session.SteadyLength, 0.1f, 3.0f, "%.2f", "How long it is, in radii of the brush");
			}
		}

		void DrawSymmetry(SculptSession& session) {
			using namespace UI;
			ComponentDrawer::DrawSectionHeader("", "Symmetry");
			Terrain::SculptSymmetry& s = session.Symmetry;
			PropertyCheckbox("Mirror X", s.MirrorX, "Every stroke also on the other side of the middle (X)");
			PropertyCheckbox("Mirror Z", s.MirrorZ);
			PropertyInt("Around", s.Radial, 1, 1, 16, "Copies of every stroke around the middle of the terrain: craters, arenas");
		}

		void DrawMask(TerrainComponent& terrain, SculptSession& session) {
			using namespace UI;
			ComponentDrawer::DrawSectionHeader("", "Mask");
			Terrain::Heightfield& h = terrain.Heights;
			Terrain::TerrainMask& mask = terrain.Mask;
			const bool painting = session.GetBrushType() == Terrain::BrushType::Mask;
			if (ButtonBlock(painting ? "Stop Painting (M)" : "Paint a Mask (M)", painting ? ButtonVariant::Primary : ButtonVariant::Default)) session.SwitchToMask();
			Tip("What it covers no brush can change. Shift takes it off");
			const int soft = std::max(static_cast<int>(h.GetResolution()) / 256, 1);
			switch (Row({ "Clear", "Invert", "Blur", "Sharpen", "Grow", "Shrink" }, 3)) {
				case 0: mask.Clear(); break;
				case 1: mask.Invert(h); break;
				case 2: mask.Blur(h, soft * 2); break;
				case 3: mask.Sharpen(h); break;
				case 4: mask.Grow(h, soft); break;
				case 5: mask.Grow(h, -soft); break;
				default: break;
			}
			// From the shape of the ground
			static glm::vec2 slope(35.0f, 90.0f), band(0.0f, 1.0f);
			PropertyRange("Slope", slope, 0.5f, "Degrees, for Mask Slopes");
			PropertyRange("Height", band, 0.01f, "Part of the way from the lowest to the highest ground, 0 to 1, for Mask Heights");
			switch (Row({ "Mask Slopes", "Mask Heights", "Mask Hollows", "Mask Ridges" }, 2)) {
				case 0: mask.FromSlope(h, slope.x, slope.y, 6.0f); break;
				case 1: {
					const glm::vec2 range = h.GetHeightRange();
					const float high = std::max(range.y - range.x, 1e-3f);
					mask.FromHeight(h, range.x + band.x * high, range.x + band.y * high, high * 0.05f);
					break;
				}
				case 2: mask.FromHollows(h, soft * 8, false); break;
				case 3: mask.FromHollows(h, soft * 8, true); break;
				default: break;
			}
			PropertyCheckbox("Show It", session.ShowMask, "The red veil over what is protected");
		}

		void DrawLayers(TerrainComponent& terrain) {
			using namespace UI;
			ComponentDrawer::DrawSectionHeader("", "Layers");
			Terrain::TerrainLayers& layers = terrain.Layers;
			Terrain::Heightfield& h = terrain.Heights;
			const auto pick = [&](const char* name, int index) {
				if (ImGui::Selectable(name, layers.Active == index, ImGuiSelectableFlags_AllowOverlap, ImVec2(ImGui::GetContentRegionAvail().x * 0.42f, 0.0f))) layers.Active = index;
			};
			for (int i = static_cast<int>(layers.List.size()) - 1; i >= 0; i--) {
				Terrain::SculptLayer& layer = layers.List[static_cast<size_t>(i)];
				ImGui::PushID(i);
				ImGui::AlignTextToFramePadding();
				pick(layer.Name.c_str(), i);
				if (ImGui::BeginPopupContextItem("LayerMenu")) {
					char name[64];
					std::snprintf(name, sizeof(name), "%s", layer.Name.c_str());
					ImGui::SetNextItemWidth(160.0f);
					if (ImGui::InputText("##Name", name, sizeof(name))) layer.Name = name;
					if (ImGui::MenuItem(layer.Locked ? "Unlock" : "Lock")) layer.Locked = !layer.Locked;
					if (ImGui::MenuItem("Duplicate")) { layers.Duplicate(h, i); ImGui::EndPopup(); ImGui::PopID(); break; }
					if (ImGui::MenuItem("Empty")) layers.Empty(h, i);
					if (ImGui::MenuItem("Bake into the Ground")) { layers.Remove(h, i, true); ImGui::EndPopup(); ImGui::PopID(); break; }
					if (ImGui::MenuItem("Delete")) { layers.Remove(h, i, false); ImGui::EndPopup(); ImGui::PopID(); break; }
					ImGui::EndPopup();
				}
				Tip("Click: sculpt on it. Right click: name, lock, duplicate, bake, delete");
				ImGui::SameLine();
				bool visible = layer.Visible;
				if (ImGui::Checkbox("##Visible", &visible)) layers.SetVisible(h, i, visible);
				Tip("Shown");
				ImGui::SameLine();
				ImGui::SetNextItemWidth(-1.0f);
				float strength = layer.Strength;
				if (UI::SliderFloat("##Strength", &strength, -1.0f, 2.0f, layer.Locked ? "%.2f (locked)" : "%.2f") && !layer.Locked) layers.SetStrength(h, i, strength);
				Tip("How much of it is in the ground. Under 0 it is turned upside down");
				ImGui::PopID();
			}
			ImGui::AlignTextToFramePadding();
			pick("Ground", -1);
			Tip("What is under all the layers");
			if (layers.List.size() < Terrain::TerrainLayers::kMost && ButtonBlock("Add a Layer")) layers.Add(h);
			Tip("What is sculpted on it is kept apart: it can be weakened, hidden or deleted later");
			if (const char* problem = layers.Problem()) TextWrapped(problem, TextVariant::Warning);
		}

		void DrawWhole(TerrainComponent& terrain, Entity entity, SculptSession& session) {
			using namespace UI;
			ComponentDrawer::DrawSectionHeader("", "Whole Ground");
			TextWrapped("The same as a brush, everywhere the mask leaves, on the active layer.", TextVariant::Muted);
			static float amount = 0.5f, size = 8.0f;
			PropertySlider("Amount", amount, 0.0f, 1.0f, "%.2f");
			PropertyFloat("Feature Size", size, 0.1f, 0.1f, 1000.0f, "Units: what is smaller than this is smoothed, sharpened or added");
			using Terrain::BrushType;
			static constexpr BrushType kTypes[] = { BrushType::Smooth, BrushType::Sharpen, BrushType::Noise, BrushType::Terrace, BrushType::ThermalErosion, BrushType::HydraulicErosion };
			const Terrain::SculptTarget on{ terrain.Heights, terrain.Mask, terrain.Layers, session.StoredShape(entity) };
			if (const int i = Row({ "Smooth", "Sharpen", "Noise", "Terrace", "Slides", "Rain" }, 3); i >= 0) {
				Terrain::BrushSettings s = session.Settings(kTypes[i]);
				s.Strength = amount;
				s.Radius = size;
				s.Texture = {};
				if (kTypes[i] == BrushType::Noise) { s.NoiseScale = 1.0f / size; s.Strength = amount * 3.0f; }
				if (kTypes[i] == BrushType::HydraulicErosion) s.ErosionDrops = static_cast<int>(terrain.Heights.GetHeights().size() / 4);
				Terrain::Brushes::ApplyEverywhere(on, s, false, kTypes[i] == BrushType::ThermalErosion ? 6 : 1);
			}
			if (Button("Keep This Shape", ButtonVariant::Default, ButtonSize::Small)) session.KeepShape(entity);
			Tip("The Restore brush paints it back later. When Sculpt mode begins the shape is kept by itself");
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
			if (session.IsSculpting()) {
				DrawBrush(session, terrain.Heights.GetSize());
				DrawLayers(terrain);
				DrawMask(terrain, session);
				DrawSymmetry(session);
				DrawWhole(terrain, entity, session);
				ComponentDrawer::DrawSectionHeader("", "Grid");
			}
			DrawGrid(terrain, entity);
			DrawPresets(entity);
			ComponentDrawer::EndIndent();
		});
	}

}
