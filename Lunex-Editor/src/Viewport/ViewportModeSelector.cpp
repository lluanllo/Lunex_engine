#include "stpch.h"
#include "ViewportModeSelector.h"

#include "Editor/Sculpt/SculptSession.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		constexpr float kPadding = 4.0f;
		const char* kModeNames[] = { "Object Mode", "Sculpt Mode" };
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

		const int mode = static_cast<int>(session.GetMode());
		if (ImGui::Button((std::string(kModeNames[mode]) + "  v").c_str())) ImGui::OpenPopup("Mode");
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Interaction mode (Sculpt: select a terrain)");
		ImVec2 end = ImGui::GetItemRectMax();
		if (session.IsSculpting()) {
			DrawBrushHeader(session);
			end.x = ImGui::GetItemRectMax().x;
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
		draw->AddRectFilled(origin, max, IM_COL32(30, 30, 30, 200), 6.0f);
		draw->AddRect(origin, max, IM_COL32(70, 70, 70, 160), 6.0f);
		draw->ChannelsMerge();
		m_Over = popup || ImGui::IsMouseHoveringRect(origin, max);
	}

	void ViewportModeSelector::DrawBrushHeader(SculptSession& session) {
		ImGui::SameLine(0.0f, 10.0f);
		ImGui::SetNextItemWidth(150.0f);
		if (ImGui::BeginCombo("##Brush", Terrain::Brushes::Info(session.GetBrushType()).Name)) {
			for (const Terrain::BrushInfo& info : Terrain::Brushes::All()) {
				if (ImGui::Selectable(info.Name, info.Type == session.GetBrushType())) session.SelectBrush(info.Type);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", info.Description);
			}
			ImGui::EndCombo();
		}
		ImGui::SameLine(0.0f, 8.0f);
		ImGui::SetNextItemWidth(90.0f);
		Terrain::BrushSettings& current = session.GetBrush();
		ImGui::DragFloat("##Radius", &current.Radius, 0.05f, 0.05f, 10000.0f, "Radius %.2f");
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Radius in terrain units ([ and ])");
		ImGui::SameLine(0.0f, 6.0f);
		ImGui::SetNextItemWidth(110.0f);
		ImGui::SliderFloat("##Strength", &current.Strength, 0.0f, 1.0f, "Strength %.2f");
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Strength (Shift+[ and ])");
	}

}
