#include "stpch.h"
#include "SculptPanel.h"

#include "Editor/Sculpt/SculptSession.h"
#include "Scene/Components.h"
#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/UIText.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex {

	namespace {
		using namespace Terrain;

		void FalloffPreview(BrushFalloff falloff) {
			float curve[32];
			for (int i = 0; i < 32; i++) curve[i] = Brushes::FalloffAt(falloff, std::abs(i - 15.5f) / 15.5f);
			ImGui::PlotLines("##Falloff", curve, 32, 0, nullptr, 0.0f, 1.05f, ImVec2(-FLT_MIN, 40.0f));
		}
	}

	void SculptPanel::OnImGuiRender(SculptSession& session, Entity terrain) {
		using namespace UI;
		if (!session.IsSculpting()) return;
		if (BeginPanel("Sculpt")) {
			if (terrain && terrain.HasComponent<TagComponent>()) TextStyled(terrain.GetComponent<TagComponent>().Tag, TextVariant::Primary);
			DrawBrushes(session);
			DrawSettings(session);
			ComponentDrawer::DrawSectionHeader("", "Keys");
			TextWrapped("Left drag: sculpt.  Ctrl: inverted.  Shift: smooth.  [ ]: radius.  Shift+[ ]: strength.  Ctrl+Z: undo a stroke.", TextVariant::Muted);
		}
		EndPanel();
	}

	void SculptPanel::DrawBrushes(SculptSession& session) {
		using namespace UI;
		ComponentDrawer::DrawSectionHeader("", "Brushes");
		const float width = std::max((ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f, 60.0f);
		int column = 0;
		for (const BrushInfo& info : Brushes::All()) {
			if (column++ % 2) ImGui::SameLine();
			if (ImGui::Selectable(info.Name, info.Type == session.GetBrushType(), 0, ImVec2(width, 0.0f))) session.SelectBrush(info.Type);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", info.Description);
		}
	}

	void SculptPanel::DrawSettings(SculptSession& session) {
		using namespace UI;
		BrushSettings& brush = session.GetBrush();
		ComponentDrawer::DrawSectionHeader("", Brushes::Info(brush.Type).Name);
		TextWrapped(Brushes::Info(brush.Type).Description, TextVariant::Muted);

		PropertyFloat("Radius", brush.Radius, 0.05f, 0.05f, 10000.0f, "In terrain units");
		PropertySlider("Strength", brush.Strength, 0.0f, 1.0f);
		std::vector<std::string> falloffs;
		for (int i = 0; i < static_cast<int>(BrushFalloff::Count); i++) falloffs.push_back(Brushes::FalloffName(static_cast<BrushFalloff>(i)));
		int falloff = static_cast<int>(brush.Falloff);
		if (PropertyDropdown("Falloff", falloff, falloffs, "How the effect fades towards the edge of the brush")) brush.Falloff = static_cast<BrushFalloff>(falloff);
		FalloffPreview(brush.Falloff);
		PropertySlider("Spacing", brush.Spacing, 0.02f, 1.0f, "%.2f", "Distance between dabs, as a fraction of the radius");

		switch (brush.Type) {
			case BrushType::Noise:
				PropertyFloat("Noise Scale", brush.NoiseScale, 0.001f, 0.001f, 10.0f, "Bumps per unit: small values, big bumps");
				break;
			case BrushType::Terrace:
				PropertyFloat("Step Height", brush.TerraceStep, 0.05f, 0.01f, 1000.0f);
				PropertySlider("Sharpness", brush.TerraceSharpness, 0.0f, 1.0f, "%.2f", "Flat steps with steep risers at 1");
				break;
			case BrushType::ThermalErosion:
				PropertySlider("Talus Angle", brush.TalusAngle, 5.0f, 80.0f, "%.0f deg", "Steepest slope that holds: steeper ones slide down");
				break;
			case BrushType::HydraulicErosion:
				PropertyInt("Drops", brush.ErosionDrops, 1.0f, 1, 1000, "Rain drops per dab");
				break;
			default:
				break;
		}
	}

}
