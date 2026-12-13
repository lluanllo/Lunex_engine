#include "stpch.h"
#include "ViewportModeSelector.h"

#include "Editor/Sculpt/SculptSession.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex {

	namespace {
		constexpr float kPadding = 4.0f;
		const char* kModeNames[] = { "Object Mode", "Sculpt Mode" };

		void Box(ImDrawList* draw, const ImVec2& min, const ImVec2& max) {
			draw->AddRectFilled(min, max, IM_COL32(30, 30, 30, 200), 6.0f);
			draw->AddRect(min, max, IM_COL32(70, 70, 70, 160), 6.0f);
		}

		void Tip(const char* text) {
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text);
		}
	}

	void ViewportModeSelector::Draw(SculptSession& session, Entity active, const ViewportRect& viewport, bool enabled) {
		m_Over = false;
		if (viewport.Size().x < 300.0f || viewport.Size().y < 120.0f) return;

		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->ChannelsSplit(2);
		draw->ChannelsSetCurrent(1);
		const ImVec2 origin(viewport.Min.x + 10.0f, viewport.Min.y + 10.0f);
		ImGui::SetCursorScreenPos(ImVec2(origin.x + kPadding, origin.y + kPadding));
		ImGui::PushID("##ViewportMode");
		ImGui::BeginDisabled(!enabled);

		// Row 1: the mode (and the brush in use)
		const int mode = static_cast<int>(session.GetMode());
		if (ImGui::Button((std::string(kModeNames[mode]) + "  v").c_str())) ImGui::OpenPopup("Mode");
		Tip("Interaction mode (Sculpt: select a terrain)");
		ImVec2 end = ImGui::GetItemRectMax();

		// Row 2 (Sculpt): the settings of the brush, like Blender's tool header
		ImVec2 settingsMin(0.0f, 0.0f), settingsMax(0.0f, 0.0f);
		if (session.IsSculpting()) {
			ImGui::SameLine(0.0f, 10.0f);
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(Terrain::Brushes::Info(session.GetBrushType()).Name);
			end.x = std::max(end.x, ImGui::GetItemRectMax().x);

			settingsMin = ImVec2(origin.x, end.y + kPadding + 6.0f);
			ImGui::SetCursorScreenPos(ImVec2(settingsMin.x + kPadding, settingsMin.y + kPadding));
			ImGui::BeginGroup();
			DrawBrushSettings(session);
			ImGui::EndGroup();
			settingsMax = ImVec2(ImGui::GetItemRectMax().x + kPadding, ImGui::GetItemRectMax().y + kPadding);
		}
		ImGui::EndDisabled();

		bool popup = false;
		if (ImGui::BeginPopup("Mode")) {
			popup = true;
			for (int i = 0; i < 2; i++) {
				const bool sculpt = i == static_cast<int>(InteractionMode::Sculpt);
				const bool allowed = !sculpt || SculptSession::CanSculpt(active);
				if (ImGui::Selectable(kModeNames[i], mode == i, allowed ? 0 : ImGuiSelectableFlags_Disabled))
					session.SetMode(static_cast<InteractionMode>(i), active);
				if (!allowed && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Select a terrain to sculpt it");
			}
			ImGui::EndPopup();
		}
		ImGui::PopID();

		draw->ChannelsSetCurrent(0);
		const ImVec2 max(end.x + kPadding, end.y + kPadding);
		Box(draw, origin, max);
		const bool settings = settingsMax.x > settingsMin.x;
		if (settings) Box(draw, settingsMin, settingsMax);
		draw->ChannelsMerge();
		m_Over = popup || ImGui::IsMouseHoveringRect(origin, max) || (settings && ImGui::IsMouseHoveringRect(settingsMin, settingsMax));
	}

	void ViewportModeSelector::DrawBrushSettings(SculptSession& session) {
		using namespace Terrain;
		BrushSettings& brush = session.GetBrush();
		auto next = [](float width) { ImGui::SameLine(0.0f, 8.0f); ImGui::SetNextItemWidth(width); };

		ImGui::SetNextItemWidth(100.0f);
		ImGui::DragFloat("##Radius", &brush.Radius, 0.05f, 0.05f, 10000.0f, "Radius %.2f");
		Tip("Radius in terrain units ([ and ])");
		next(120.0f);
		ImGui::SliderFloat("##Strength", &brush.Strength, 0.0f, 1.0f, "Strength %.2f");
		Tip("Strength (Shift+[ and ])");
		next(110.0f);
		if (ImGui::BeginCombo("##Falloff", Brushes::FalloffName(brush.Falloff))) {
			for (int i = 0; i < static_cast<int>(BrushFalloff::Count); i++) {
				const BrushFalloff falloff = static_cast<BrushFalloff>(i);
				if (ImGui::Selectable(Brushes::FalloffName(falloff), falloff == brush.Falloff)) brush.Falloff = falloff;
			}
			ImGui::EndCombo();
		}
		Tip("How the effect fades towards the edge of the brush");
		next(110.0f);
		ImGui::SliderFloat("##Spacing", &brush.Spacing, 0.02f, 1.0f, "Spacing %.2f");
		Tip("Distance between dabs, as a fraction of the radius");

		switch (brush.Type) {
			case BrushType::Noise:
				next(120.0f);
				ImGui::DragFloat("##NoiseScale", &brush.NoiseScale, 0.001f, 0.001f, 10.0f, "Noise Scale %.3f");
				Tip("Bumps per unit: small values, big bumps");
				break;
			case BrushType::Terrace:
				next(110.0f);
				ImGui::DragFloat("##Step", &brush.TerraceStep, 0.05f, 0.01f, 1000.0f, "Step %.2f");
				Tip("Height of a step");
				next(120.0f);
				ImGui::SliderFloat("##Sharpness", &brush.TerraceSharpness, 0.0f, 1.0f, "Sharpness %.2f");
				Tip("Flat steps with steep risers at 1");
				break;
			case BrushType::ThermalErosion:
				next(120.0f);
				ImGui::SliderFloat("##Talus", &brush.TalusAngle, 5.0f, 80.0f, "Talus %.0f deg");
				Tip("Steepest slope that holds: steeper ones slide down");
				break;
			case BrushType::HydraulicErosion:
				next(100.0f);
				ImGui::SliderInt("##Drops", &brush.ErosionDrops, 1, 1000, "Drops %d");
				Tip("Rain drops per dab");
				break;
			default:
				break;
		}
	}

}
