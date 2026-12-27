#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Gameplay/Footsteps.h"
#include "Scene/Components.h"
#include "Scene/Systems/LooseGroundSystem.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <cstdio>

// Snow, sand, ash and mud

namespace Lunex::Inspectors {

	namespace {
		bool Is(const LooseGroundComponent& c, LooseGroundPreset preset) {
			LooseGroundComponent like;
			ApplyLooseGroundPreset(like, preset);
			return like.Repose == c.Repose && like.PackedRepose == c.PackedRepose && like.Packs == c.Packs && like.Strength == c.Strength && like.ToSides == c.ToSides && like.Color == c.Color && like.PackedColor == c.PackedColor;
		}
		// What its strength means for someone who walks on it
		const char* Holds(float pascals) {
			return pascals < 2500.0f ? "a person sinks deep in it" : pascals < 8000.0f ? "a person leaves deep prints" : pascals < 20000.0f ? "a person leaves shallow prints" : "it holds a person, not a heavy thing";
		}
	}

	void DrawLooseGround(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<LooseGroundComponent>("Loose Ground", entity, [](LooseGroundComponent& c) {
			const auto s = LooseGroundSystem::StatusOf(c);
			char text[160];
			if (!s.Ready) TextStyled("Measuring its ground...", TextVariant::Muted);
			else {
				if (s.Milliseconds > 0.0) std::snprintf(text, sizeof(text), "%.2f ms a step, %d of %d tiles moving, %d things on it", s.Milliseconds, s.Awake, s.Tiles, s.Bodies);
				else std::snprintf(text, sizeof(text), "%d cells of %.1f cm, %d triangles", s.Cells, s.Cell * 100.0f, s.Triangles);
				TextStyled(text, TextVariant::Muted);
				if (s.Flying || s.Lying) { std::snprintf(text, sizeof(text), "%d lumps flying, %d lying on it", s.Flying, s.Lying); TextStyled(text, TextVariant::Muted); }
				if (s.NoGround) TextWrapped("There is no ground under it: put it on something, or give it more Reach.", TextVariant::Warning);
				else if (s.Cell > c.CellSize * 1.05f) TextWrapped("It is too large for cells as small as asked for. Several smaller ones side by side can have them.", TextVariant::Muted);
			}

			ComponentDrawer::BeginIndent();
			const float width = (ImGui::GetContentRegionAvail().x - 2.0f * ImGui::GetStyle().ItemSpacing.x) / 3.0f;
			for (int i = 0; i < static_cast<int>(LooseGroundPreset::Count); i++) {
				const auto preset = static_cast<LooseGroundPreset>(i);
				if (i % 3) SameLine();
				if (Button(LooseGroundPresetName(preset), Is(c, preset) ? ButtonVariant::Primary : ButtonVariant::Default, ButtonSize::Small, { width, 0.0f })) ApplyLooseGroundPreset(c, preset);
			}
			PropertyEnum("Shape", c.Kind, { "Layer", "Heap" }, "A layer is as thick everywhere. A heap is a cone, highest in the middle");
			PropertyDragVec2("Size", c.Size, 0.05f);
			c.Size = glm::clamp(c.Size, glm::vec2(0.2f), glm::vec2(500.0f));
			PropertyFloat("Thickness", c.Thickness, 0.005f, 0.0f, 20.0f, "Metres. Of a heap, in the middle");
			PropertySlider("Uneven", c.Uneven, 0.0f, 1.0f, "%.2f", "How much its thickness changes from place to place");
			if (c.Kind == LooseGroundComponent::Shape::Layer) PropertyFloat("Edge", c.Edge, 0.01f, 0.0f, 50.0f, "Metres in which it gets thinner towards its edge");
			PropertyFloat("Reach", c.Reach, 0.02f, 0.05f, 500.0f, "Metres over and under this entity where it looks for the ground. It lies on the highest thing it finds: lower it under a roof");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "How It Behaves");
			ComponentDrawer::BeginIndent();
			float kilo = c.Strength * 0.001f;
			if (PropertyFloat("Strength", kilo, 0.05f, 0.01f, 500.0f, "kPa that it holds before it is packed. Fresh snow 3, dry sand 9, old snow 25")) c.Strength = kilo * 1000.0f;
			TextStyled(Holds(c.Strength), TextVariant::Muted);
			PropertySlider("Packs", c.Packs, 0.0f, 0.95f, "%.2f", "How much thinner it can get where it is pressed: snow 0.65, sand 0.12");
			PropertySlider("To The Sides", c.ToSides, 0.0f, 1.0f, "%.2f", "How much of what is pressed makes a rim round it instead of packing");
			PropertyFloat("Angle", c.Repose, 0.2f, 1.0f, 85.0f, "Degrees. Steeper than this, it slides");
			PropertyFloat("Packed Angle", c.PackedRepose, 0.2f, 1.0f, 85.0f, "The same where it is packed: the walls of a print");
			PropertySlider("Flow", c.Flow, 0.02f, 1.0f, "%.2f", "How fast it slides: mud slowly, sand fast");
			PropertyFloat("Friction", c.Friction, 0.005f, 0.0f, 3.0f, "Of what lies on it");
			PropertySlider("Slows", c.Slows, 0.0f, 1.0f, "%.2f", "How much it slows down characters that are knee deep in it");
			PropertyFloat("Falls", c.Falls, 0.05f, -1000.0f, 1000.0f, "Centimetres that fall on it each minute while playing, but under a roof or a thing. Below 0 it melts");
			PropertySlider("Drifts", c.Drifts, 0.0f, 4.0f, "%.2f", "How fast the wind of a Force Field carries it. It takes it from what faces the wind and leaves it behind walls and things");
			if (c.Drifts > 0.0f) PropertyFloat("Wind To Move", c.WindFrom, 0.1f, 0.5f, 100.0f, "m/s of the wind that begins to carry it. Fresh snow 5, dry sand 6, wet sand 18");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Lumps");
			ComponentDrawer::BeginIndent();
			PropertySlider("Lumps", c.Lumps, 0.0f, 1.0f, "%.2f", "Of what is pushed aside, how much breaks off and flies. Where it lands it is ground again");
			float lump = c.LumpSize * 100.0f;
			if (PropertyFloat("Lump Size", lump, 0.05f, 0.2f, 50.0f, "Centimetres across, of a common one: there are smaller and larger ones")) c.LumpSize = lump * 0.01f;
			PropertySlider("Stay", c.LumpsStay, 0.0f, 1.0f, "%.2f", "How many of them are still seen once they lie there: snow and gravel nearly all, dry sand few");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Look");
			ComponentDrawer::BeginIndent();
			PropertyColor("Color", c.Color);
			PropertyColor("Packed Color", c.PackedColor, "Where something pressed it");
			PropertySlider("Roughness", c.Roughness, 0.05f, 1.0f, "%.2f");
			PropertySlider("Glow", c.Glow, 0.0f, 1.0f, "%.2f", "How much light goes through it: snow");
			PropertySlider("Sparkle", c.Sparkle, 0.0f, 1.0f, "%.2f", "Grains that shine");
			float grain = c.Grain * 100.0f;
			if (PropertyFloat("Grain", grain, 0.01f, 0.1f, 50.0f, "Centimetres, of the small bumps that are only drawn")) c.Grain = grain * 0.01f;
			PropertySlider("Dust", c.Dust, 0.0f, 4.0f, "%.2f", "How much flies when something moves in it");
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("A material of your own on this entity is used instead of these.\nIts Color Attribute node says how packed it is (red), its thickness (green) how deep the print is (blue)\nand how stirred up it is (alpha)");
			const auto& surfaces = Footsteps::Surfaces();
			int at = 0;
			std::vector<const char*> names;
			for (size_t i = 0; i < surfaces.size(); i++) { names.push_back(surfaces[i].c_str()); if (surfaces[i] == c.Surface) at = static_cast<int>(i); }
			if (PropertyDropdown("Footsteps", at, names.data(), static_cast<int>(names.size()), "What steps on it sound like")) c.Surface = surfaces[static_cast<size_t>(at)];
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Quality");
			ComponentDrawer::BeginIndent();
			float cell = c.CellSize * 100.0f;
			if (PropertyFloat("Cell Size", cell, 0.05f, 2.0f, 100.0f, "Centimetres. Smaller: finer prints. Half the size costs four times more")) c.CellSize = cell * 0.01f;
			ComponentDrawer::EndIndent();
		});
	}

}
