#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Editor/Sculpt/TerrainActions.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/WaterSystem.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"
#include "Viewport/CurveTool.h"

#include <imgui.h>

#include <cstdio>

// Water: a lake, a river along a curve or a jet

namespace Lunex::Inspectors {

	namespace {
		bool LooksLike(const WaterComponent& a, const WaterComponent& b) {
			return a.Color == b.Color && a.Clarity == b.Clarity && a.FoamColor == b.FoamColor && a.Foam == b.Foam && a.Ripples == b.Ripples && a.RippleSize == b.RippleSize && a.Roughness == b.Roughness && a.Density == b.Density;
		}

		void Report(Entity entity, WaterComponent& c) {
			using namespace UI;
			const auto s = WaterSystem::StatusOf(c);
			char text[160];
			if (c.Kind == WaterComponent::Shape::River && !s.Curve) {
				if (c.Curve || entity.HasComponent<CurveComponent>()) TextWrapped("Its curve needs two points: click on the ground of the viewport to draw it.", TextVariant::Warning);
				else {
					TextWrapped("It needs a curve to go along: choose one below, or draw it now.", TextVariant::Warning);
					if (Button("Draw Its Curve", ButtonVariant::Primary, ButtonSize::Small)) {
						entity.AddComponent<CurveComponent>().Points.clear();
						CurveTool::DrawNext();
					}
				}
				return;
			}
			if (!s.Ready) { TextStyled("Measuring its ground...", TextVariant::Muted); return; }
			if (c.Kind == WaterComponent::Shape::Jet) return;
			if (s.Milliseconds > 0.0) std::snprintf(text, sizeof(text), "%d cells, %.2f ms a step, %d things in it", s.Cells, s.Milliseconds, s.Bodies);
			else if (c.Kind == WaterComponent::Shape::River) std::snprintf(text, sizeof(text), "%.0f m long, %d cells", s.Length, s.Cells);
			else std::snprintf(text, sizeof(text), "%d cells", s.Cells);
			TextStyled(text, TextVariant::Muted);
			if (s.Dry) TextWrapped("The ground covers all of it: raise it, or dig where it goes.", TextVariant::Warning);
			if (entity.GetScene()->GetAllEntitiesWith<TerrainComponent>().size() > 0) {
				if (Button("Dig Its Bed", s.Dry ? ButtonVariant::Primary : ButtonVariant::Default, ButtonSize::Small)) TerrainActions::DigWaterBed(entity);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Makes the terrain fit it: a bed as deep as its Depth, with banks round it.\nWhere the ground is lower, the banks are raised");
			}
			if (s.Climbs > 0.05f) { std::snprintf(text, sizeof(text), "It climbs %.1f m on its way. Water only goes down: lower the points that come after.", s.Climbs); TextWrapped(text, TextVariant::Warning); }
			if (s.Folds) TextWrapped("It is too wide for one of its bends and folds over itself: open the bend or make it narrower.", TextVariant::Warning);
		}
	}

	void DrawWater(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<WaterComponent>("Water", entity, [entity](WaterComponent& c) mutable {
			Report(entity, c);
			ComponentDrawer::BeginIndent();
			PropertyEnum("Is A", c.Kind, { "Lake", "River", "Jet" }, "A lake fills a rectangle up to the ground. A river goes along a curve. A jet comes out of the entity, forwards");
			const bool jet = c.Kind == WaterComponent::Shape::Jet, river = c.Kind == WaterComponent::Shape::River;
			if (c.Kind == WaterComponent::Shape::Lake) { PropertyDragVec2("Size", c.Size, 0.1f); c.Size = glm::clamp(c.Size, glm::vec2(0.1f), glm::vec2(2000.0f)); }
			if (river) {
				PropertyEntity("Curve", entity.GetScene(), c.Curve, "Its own", false);
				PropertyFloat("Width", c.Width, 0.05f, 0.1f, 500.0f, "Metres. Its banks can be nearer: the ground decides");
			}
			if (jet) {
				PropertyFloat("Radius", c.Radius, 0.002f, 0.005f, 5.0f, "Metres, as it comes out");
				PropertyFloat("Reach", c.Reach, 0.05f, 0.1f, 20.0f, "Seconds that its water flies at most, if it hits nothing before");
			}
			else PropertyFloat("Depth", c.Depth, 0.02f, 0.05f, 200.0f, "Metres at most: the ground may leave it less");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Movement");
			ComponentDrawer::BeginIndent();
			if (jet) PropertyFloat("Speed", c.Speed, 0.05f, 0.05f, 100.0f, "m/s, as it comes out");
			if (river) {
				PropertyFloat("Current", c.Speed, 0.02f, -20.0f, 20.0f, "m/s on average. Faster where it is narrow or steep, and round the rocks. Below 0 it goes the other way");
				PropertySlider("Turbulence", c.Turbulence, 0.0f, 3.0f, "%.2f", "How much the current ruffles it where it breaks");
			}
			if (!jet) {
				PropertyFloat("Waves", c.Waves, 0.002f, 0.0f, 5.0f, "Metres: how high the waves of the wind are. What floats goes up and down with them");
				PropertyFloat("Wave Length", c.WaveLength, 0.02f, 0.2f, 200.0f, "Metres from one to the next");
				PropertyFloat("Wind", c.Wind, 0.5f, -360.0f, 360.0f, "Degrees: where it blows to. 0 is north (-Z)");
				PropertyFloat("Damping", c.Damping, 0.01f, 0.0f, 20.0f, "How soon the waves that things make die");
				if (!river) PropertyCheckbox("Only Basins", c.OnlyBasins, "Only where something closes round it: a fountain, a bath, a well. Its rectangle has to be larger than that. Otherwise all the ground under it that is lower than the water gets wet");
				if (!river) PropertyCheckbox("Open Edges", c.OpenEdges, "Waves go on out of it: a piece of the sea. Otherwise they come back, like in a pool");
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "What Is In It");
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Pushes Things", c.Floats, jet ? "It pushes the bodies that it hits" : "Bodies lighter than the water float, and the current carries them");
			if (c.Floats) {
				PropertyFloat("Density", c.Density, 2.0f, 1.0f, 20000.0f, "kg per cubic metre. Water is 1000. A body floats when it weighs less than the water in its place");
				if (!jet) PropertyFloat("Drag", c.Drag, 0.02f, 0.0f, 50.0f, "How much it holds back what moves in it: mud 6");
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Look");
			ComponentDrawer::BeginIndent();
			const float width = (ImGui::GetContentRegionAvail().x - 2.0f * ImGui::GetStyle().ItemSpacing.x) / 3.0f;
			for (int i = 0; i < static_cast<int>(WaterPreset::Count); i++) {
				const auto preset = static_cast<WaterPreset>(i);
				WaterComponent like = c;
				ApplyWaterPreset(like, preset);
				if (i % 3) SameLine();
				if (Button(WaterPresetName(preset), LooksLike(like, c) ? ButtonVariant::Primary : ButtonVariant::Default, ButtonSize::Small, { width, 0.0f })) ApplyWaterPreset(c, preset);
			}
			PropertyColor("Color", c.Color, "Of what floats in it: what is left where nothing else is seen through it");
			PropertyFloat("Clarity", c.Clarity, 0.02f, 0.02f, 200.0f, "Metres until nothing is seen through it");
			PropertySlider("Ripples", c.Ripples, 0.0f, 1.5f, "%.2f", "Small waves that are only drawn. They go with the current");
			PropertyFloat("Ripple Size", c.RippleSize, 0.01f, 0.05f, 50.0f, "Metres");
			PropertySlider("Roughness", c.Roughness, 0.02f, 1.0f, "%.2f");
			PropertySlider("Refraction", c.Refraction, 0.0f, 2.0f, "%.2f", "How much it bends what is seen through it");
			PropertyColor("Foam Color", c.FoamColor);
			PropertySlider("Foam", c.Foam, 0.0f, 3.0f, "%.2f", "On the shore, where the current breaks and where things move");
			PropertyFloat("Foam Life", c.FoamLife, 0.05f, 0.1f, 60.0f, "Seconds");
			ComponentDrawer::EndIndent();

			if (!jet) {
				ComponentDrawer::DrawSectionHeader("", "Quality");
				ComponentDrawer::BeginIndent();
				PropertyFloat("Cell Size", c.CellSize, 0.005f, 0.03f, 10.0f, "Metres. Smaller: finer waves round smaller things. Half the size costs four times more; a large lake uses larger ones than asked for");
				ComponentDrawer::EndIndent();
			}
		});
	}

}
