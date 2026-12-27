#include "stpch.h"
#include "MultiplayerPanel.h"

#include "Editor/Scene/PlayNetwork.h"
#include "Network/NetSession.h"
#include "Scene/Components.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex {

	namespace {
		constexpr size_t kSeconds = 90;
		constexpr ImU32 kUp = IM_COL32(255, 168, 76, 255), kDown = IM_COL32(96, 180, 255, 255);

		ImVec4 PingColor(float ms) {
			return (ms < 60.0f ? UI::Colors::Success() : ms < 140.0f ? UI::Colors::Warning() : UI::Colors::Danger()).ToImVec4();
		}
	}

	void MultiplayerPanel::OnImGuiRender() {
		if (!m_IsOpen) return;
		ImGui::SetNextWindowSize(ImVec2(440.0f, 560.0f), ImGuiCond_FirstUseEver);
		if (UI::BeginPanel("Multiplayer", &m_IsOpen)) {
			if (NetSession::GetRole() == NetSession::Role::Offline) {
				m_History.clear();
				DrawBeforePlay();
			}
			else {
				DrawTraffic();
				DrawPlayers();
				DrawObjects();
				DrawNetwork();
			}
		}
		UI::EndPanel();
	}

	// ============================================================================
	// Without a session
	// ============================================================================

	void MultiplayerPanel::DrawBeforePlay() {
		using namespace UI;
		PlayNetwork::Options& o = PlayNetwork::Get();
		ComponentDrawer::DrawSectionHeader("", "The Next Play");
		PropertyInt("Players", o.Players, 1, 1, 4, "More than 1: this editor hosts the game and opens a window for each of the others, which join it");
		if (o.Players > 1) TextStyled("They load the scene from its file: save it first", TextVariant::Muted);
		else TextStyled("With more than one, what they send each other shows here", TextVariant::Muted);
		ComponentDrawer::DrawSectionHeader("", "A Worse Network");
		PropertyFloat("Lag", o.LagMs, 1.0f, 0.0f, 1000.0f, "Milliseconds each packet takes, for every player");
		PropertyFloat("Jitter", o.JitterMs, 1.0f, 0.0f, 500.0f, "Milliseconds more, at random");
		PropertyFloat("Loss", o.LossPercent, 0.5f, 0.0f, 50.0f, "Packets of each hundred that never arrive");
		if (!PlayNetwork::LastError().empty()) TextWrapped(PlayNetwork::LastError(), TextVariant::Danger);
	}

	// ============================================================================
	// What goes and comes
	// ============================================================================

	void MultiplayerPanel::DrawTraffic() {
		const NetSession::Stats stats = NetSession::GetStats();
		if (ImGui::GetTime() - m_LastMoment >= 1.0) {
			m_LastMoment = ImGui::GetTime();
			m_History.push_back({ stats.SentKBs, stats.ReceivedKBs });
			while (m_History.size() > kSeconds) m_History.pop_front();
		}
		ImGui::AlignTextToFramePadding();
		ImGui::Text("%s, port %u", NetSession::IsServer() ? "Hosting" : NetSession::IsConnected() ? "Joined" : "Joining", NetSession::GetPort());
		ImGui::SameLine();
		ImGui::TextDisabled("  %u objects", stats.Objects);

		float top = 4.0f;
		for (const Moment& m : m_History) top = std::max({ top, m.Sent * 1.15f, m.Received * 1.15f });
		const float w = ImGui::GetContentRegionAvail().x, h = 84.0f;
		const ImVec2 p = ImGui::GetCursorScreenPos();
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(UI::Colors::BgDark().ToImVec4()), 3.0f);
		const auto line = [&](float Moment::* field, ImU32 color) {
			for (size_t i = 1; i < m_History.size(); i++) {
				const float step = w / static_cast<float>(kSeconds - 1), start = w - step * static_cast<float>(m_History.size() - 1);
				dl->AddLine(ImVec2(p.x + start + step * static_cast<float>(i - 1), p.y + h - m_History[i - 1].*field / top * h),
					ImVec2(p.x + start + step * static_cast<float>(i), p.y + h - m_History[i].*field / top * h), color, 1.6f);
			}
		};
		line(&Moment::Received, kDown);
		line(&Moment::Sent, kUp);
		char text[64];
		std::snprintf(text, sizeof(text), "%.0f KB/s", top);
		dl->AddText(ImVec2(p.x + 5.0f, p.y + 3.0f), IM_COL32(255, 255, 255, 90), text);
		ImGui::Dummy(ImVec2(w, h + 2.0f));
		ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kUp), "Up %.1f KB/s", stats.SentKBs);
		ImGui::SameLine();
		ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDown), "  Down %.1f KB/s", stats.ReceivedKBs);
		ImGui::SameLine();
		ImGui::TextDisabled("   %u objects in this tick", stats.Sent);
		if (stats.Waiting) {
			ImGui::TextColored(UI::Colors::Warning().ToImVec4(), "%u did not fit: they wait for the next ones", stats.Waiting);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Raise the limit below, or give the far ones a Detail Distance and the least important ones less Priority");
		}
	}

	// ============================================================================
	// Players
	// ============================================================================

	void MultiplayerPanel::DrawPlayers() {
		UI::ComponentDrawer::DrawSectionHeader("", "Players");
		if (!ImGui::BeginTable("##Players", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) return;
		ImGui::TableSetupColumn("Player", 0, 2.4f);
		ImGui::TableSetupColumn("Ping", 0, 1.0f);
		ImGui::TableSetupColumn("Loss", 0, 1.0f);
		ImGui::TableSetupColumn("State", 0, 1.4f);
		ImGui::TableHeadersRow();
		for (const NetSession::Player& p : NetSession::GetPlayers()) {
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::PushID(static_cast<int>(p.Id));
			char label[96];
			std::snprintf(label, sizeof(label), "%u  %s", p.Id, p.Name.c_str());
			if (ImGui::Selectable(label, false, ImGuiSelectableFlags_SpanAllColumns)) if (Entity body = NetSession::FindPlayerObject(p.Id); body && OnSelect) OnSelect(body);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click: select its object");
			ImGui::PopID();
			const bool here = p.Id == NetSession::LocalPlayer();
			ImGui::TableNextColumn();
			if (here) ImGui::TextDisabled("-"); else ImGui::TextColored(PingColor(p.PingMs), "%.0f ms", p.PingMs);
			ImGui::TableNextColumn();
			if (here) ImGui::TextDisabled("-"); else ImGui::Text("%.0f %%", p.LossPercent);
			ImGui::TableNextColumn();
			ImGui::TextDisabled("%s", here ? "this one" : p.InScene ? "playing" : "loading");
		}
		ImGui::EndTable();
	}

	// ============================================================================
	// Objects
	// ============================================================================

	void MultiplayerPanel::DrawObjects() {
		UI::ComponentDrawer::DrawSectionHeader("", "What Costs Most");
		std::vector<NetSession::ObjectInfo> objects = NetSession::GetObjects();
		if (objects.empty()) { UI::TextStyled("No entity of the scene has a Network Object", UI::TextVariant::Muted); return; }
		std::sort(objects.begin(), objects.end(), [](const auto& a, const auto& b) { return a.KBs > b.KBs; });
		const size_t moving = static_cast<size_t>(std::count_if(objects.begin(), objects.end(), [](const auto& o) { return !o.Rest; }));
		ImGui::TextDisabled("%zu changing, %zu at rest (they cost nothing)", moving, objects.size() - moving);
		const float most = std::max(objects.front().KBs, 0.01f);
		for (size_t i = 0; i < std::min<size_t>(moving, 12); i++) {
			const NetSession::ObjectInfo& o = objects[i];
			ImGui::PushID(static_cast<int>(i));
			const ImVec2 p = ImGui::GetCursorScreenPos();
			const float w = ImGui::GetContentRegionAvail().x, h = ImGui::GetTextLineHeightWithSpacing();
			ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + w * o.KBs / most, p.y + h - 2.0f), IM_COL32(255, 168, 76, 46), 2.0f);
			Entity entity = o.Object;
			if (ImGui::Selectable(entity.GetName().c_str()) && OnSelect) OnSelect(entity);
			ImGui::SameLine(w * 0.55f);
			if (o.Owner) ImGui::TextDisabled("player %u", o.Owner); else ImGui::TextDisabled("server");
			ImGui::SameLine(w * 0.8f);
			ImGui::Text("%.2f KB/s", o.KBs);
			ImGui::PopID();
		}
	}

	// ============================================================================
	// The network
	// ============================================================================

	void MultiplayerPanel::DrawNetwork() {
		using namespace UI;
		NetSession::Settings& s = NetSession::GetSettings();
		if (NetSession::IsServer()) {
			ComponentDrawer::DrawSectionHeader("", "Limits");
			PropertyFloat("Most to Each Player", s.MaxKBs, 1.0f, 0.0f, 100000.0f, "KB in a second (0: no limit). What does not fit goes later, the important and near things first");
			PropertyFloat("Tick Rate", s.TickRate, 0.5f, 5.0f, 120.0f, "States in a second. The players that join get it from the server: change it before they do");
		}
		ComponentDrawer::DrawSectionHeader("", "A Worse Network");
		PropertyFloat("Lag", s.SimulatedLatencyMs, 1.0f, 0.0f, 1000.0f, "Milliseconds more that what arrives here takes");
		PropertyFloat("Jitter", s.SimulatedJitterMs, 1.0f, 0.0f, 500.0f, "Milliseconds more, at random");
		PropertyFloat("Loss", s.SimulatedLossPercent, 0.5f, 0.0f, 50.0f, "States of each hundred that do not arrive here");
	}

}
