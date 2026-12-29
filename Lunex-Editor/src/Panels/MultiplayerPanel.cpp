#include "stpch.h"
#include "MultiplayerPanel.h"
#include "Editor/Layout/EditorLayouts.h"

#include "Editor/Scene/PlayNetwork.h"
#include "Network/NetSession.h"
#include "Scene/Components.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Components/PropertyCard.h"
#include "UI/Components/Readouts.h"
#include "UI/Controls/EmptyState.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex {

	namespace {
		constexpr size_t kSeconds = 90;

		UI::Color PingColor(float ms) { return ms < 60.0f ? UI::Colors::Success() : ms < 140.0f ? UI::Colors::Warning() : UI::Colors::Danger(); }
		UI::Color UpColor() { return UI::Colors::Warning(); }
		UI::Color DownColor() { return UI::Colors::Info(); }

		std::string Text(const char* format, float value) {
			char text[32];
			std::snprintf(text, sizeof(text), format, value);
			return text;
		}

		// Networks people have, to try the game as they will play it
		struct Network { const char* Name; const char* Help; float LagMs, JitterMs, LossPercent; };
		constexpr Network kNetworks[] = {
			{ "None", "The network as it is", 0.0f, 0.0f, 0.0f },
			{ "Cable", "Another city, a good line", 25.0f, 4.0f, 0.0f },
			{ "Wi-Fi", "A house with more people on it", 45.0f, 18.0f, 1.0f },
			{ "Mobile", "4G on the move", 85.0f, 40.0f, 3.0f },
			{ "Terrible", "The game should still be playable", 200.0f, 90.0f, 10.0f },
		};

		void WorseNetwork(float& lag, float& jitter, float& loss, const char* whose) {
			if (!UI::BeginPropertyCard("Try a Worse Network", { .Symbol = UI::Icon::Wind })) return;
			const float each = (ImGui::GetContentRegionAvail().x - 4.0f * static_cast<float>(std::size(kNetworks) - 1)) / static_cast<float>(std::size(kNetworks));
			for (const Network& n : kNetworks) {
				if (&n != kNetworks) ImGui::SameLine(0.0f, 4.0f);
				const bool on = lag == n.LagMs && jitter == n.JitterMs && loss == n.LossPercent;
				if (UI::Button(n.Name, on ? UI::ButtonVariant::Primary : UI::ButtonVariant::Default, UI::ButtonSize::Medium, UI::Size(each, 0.0f))) {
					lag = n.LagMs; jitter = n.JitterMs; loss = n.LossPercent;
				}
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s: %.0f ms, up to %.0f more, %.0f %% lost", n.Help, n.LagMs, n.JitterMs, n.LossPercent);
			}
			UI::PropertyFloat("Lag (ms)", lag, 1.0f, 0.0f, 1000.0f, whose);
			UI::PropertyFloat("Jitter (ms)", jitter, 1.0f, 0.0f, 500.0f, "More than the lag, a different time for each packet");
			UI::PropertyFloat("Loss (%)", loss, 0.5f, 0.0f, 50.0f, "Packets of each hundred that never arrive");
			UI::EndPropertyCard();
		}
	}

	void MultiplayerPanel::OnImGuiRender() {
		if (!m_IsOpen) return;
		ImGui::SetNextWindowSize(ImVec2(440.0f, 560.0f), ImGuiCond_FirstUseEver);
		EditorLayouts::Place("Multiplayer");
		if (UI::BeginPanel("Multiplayer", &m_IsOpen)) {
			if (NetSession::GetRole() == NetSession::Role::Offline) {
				m_Sent.clear();
				m_Received.clear();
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
		if (BeginPropertyCard("The Next Play", { .Symbol = Icon::Play })) {
			BeginPropertyRow("Players", "More than 1: this editor hosts the game and opens a window for each of the others, which join it");
			constexpr int kMost = 4;
			const float each = (ImGui::GetContentRegionAvail().x - 4.0f * (kMost - 1)) / kMost;
			for (int n = 1; n <= kMost; n++) {
				if (n > 1) ImGui::SameLine(0.0f, 4.0f);
				if (Button(std::to_string(n) + "##players", o.Players == n ? ButtonVariant::Primary : ButtonVariant::Default, ButtonSize::Medium, Size(each, 0.0f))) o.Players = n;
			}
			EndPropertyRow();
			if (o.Players > 1) Note(Icon::Save, Colors::Info(), "The others load the scene from its file: save it first");
			else TextWrapped("With more than one, who is in and what they send each other shows here while the game plays.", TextVariant::Muted);
			EndPropertyCard();
		}
		WorseNetwork(o.LagMs, o.JitterMs, o.LossPercent, "Time each packet takes, for every player");
		if (!PlayNetwork::LastError().empty()) Note(Icon::Info, Colors::Danger(), PlayNetwork::LastError());
	}

	// ============================================================================
	// What goes and comes
	// ============================================================================

	void MultiplayerPanel::DrawTraffic() {
		const NetSession::Stats stats = NetSession::GetStats();
		if (ImGui::GetTime() - m_LastMoment >= 1.0) {
			m_LastMoment = ImGui::GetTime();
			for (auto [values, now] : { std::pair{ &m_Sent, stats.SentKBs }, std::pair{ &m_Received, stats.ReceivedKBs } }) {
				if (values->size() >= kSeconds) values->erase(values->begin());
				values->push_back(now);
			}
		}
		const bool server = NetSession::IsServer(), in = server || NetSession::IsConnected();
		UI::Pill(server ? "Hosting" : in ? "Joined" : "Joining", in ? UI::Colors::Success() : UI::Colors::Warning());
		ImGui::SameLine();
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("port %u", NetSession::GetPort());

		UI::Tiles({
			{ "Up", Text("%.1f KB/s", stats.SentKBs), UpColor() },
			{ "Down", Text("%.1f KB/s", stats.ReceivedKBs), DownColor() },
			{ "Players", std::to_string(NetSession::GetPlayers().size()) },
			{ "Objects", std::to_string(stats.Objects), UI::Colors::TextPrimary(), "Entities with a Network Object" },
			{ "This Tick", std::to_string(stats.Sent), UI::Colors::TextPrimary(), "Objects whose state went in the last one: the others have not changed" },
		});
		UI::Plot("##Traffic", { { "Up", m_Sent, UpColor() }, { "Down", m_Received, DownColor() } }, kSeconds, "%.1f KB/s", 4.0f);
		if (stats.Waiting) UI::Note(UI::Icon::Info, UI::Colors::Warning(), std::to_string(stats.Waiting) +
			" states did not fit and wait. Raise the limit below, or give the far ones a Detail Distance and the least important ones less Priority");
	}

	// ============================================================================
	// Players
	// ============================================================================

	void MultiplayerPanel::DrawPlayers() {
		if (!UI::BeginPropertyCard("Players", { .Symbol = UI::Icon::EntityGroup })) return;
		if (ImGui::BeginTable("##Players", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
			ImGui::TableSetupColumn("Player", 0, 2.4f);
			ImGui::TableSetupColumn("Ping", 0, 1.0f);
			ImGui::TableSetupColumn("Loss", 0, 1.0f);
			ImGui::TableSetupColumn("State", 0, 1.4f);
			ImGui::TableHeadersRow();
			for (const NetSession::Player& p : NetSession::GetPlayers()) {
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::PushID(static_cast<int>(p.Id));
				ImGui::AlignTextToFramePadding();
				const std::string label = std::to_string(p.Id) + "  " + p.Name;
				if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_SpanAllColumns)) if (Entity body = NetSession::FindPlayerObject(p.Id); body && OnSelect) OnSelect(body);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click: select its object");
				ImGui::PopID();
				const bool here = p.Id == NetSession::LocalPlayer();
				ImGui::TableNextColumn();
				if (here) ImGui::TextDisabled("-"); else UI::TextColored(PingColor(p.PingMs), "%.0f ms", p.PingMs);
				ImGui::TableNextColumn();
				if (here) ImGui::TextDisabled("-"); else ImGui::Text("%.0f %%", p.LossPercent);
				ImGui::TableNextColumn();
				UI::Pill(here ? "this one" : p.InScene ? "playing" : "loading", here ? UI::Colors::TextSecondary() : p.InScene ? UI::Colors::Success() : UI::Colors::Warning());
			}
			ImGui::EndTable();
		}
		UI::EndPropertyCard();
	}

	// ============================================================================
	// Objects
	// ============================================================================

	void MultiplayerPanel::DrawObjects() {
		if (!UI::BeginPropertyCard("What Costs Most", { .Symbol = UI::Icon::Chart })) return;
		std::vector<NetSession::ObjectInfo> objects = NetSession::GetObjects();
		std::sort(objects.begin(), objects.end(), [](const auto& a, const auto& b) { return a.KBs > b.KBs; });
		const size_t moving = static_cast<size_t>(std::count_if(objects.begin(), objects.end(), [](const auto& o) { return !o.Rest; }));
		if (objects.empty()) UI::TextWrapped("No entity of the scene has a Network Object", UI::TextVariant::Muted);
		else ImGui::TextDisabled("%zu changing, %zu at rest (they cost nothing)", moving, objects.size() - moving);
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, 2.0f));
		for (size_t i = 0; i < std::min<size_t>(moving, 12); i++) {
			const NetSession::ObjectInfo& o = objects[i];
			Entity entity = o.Object;
			ImGui::PushID(static_cast<int>(i));
			if (UI::BarRow("##object", entity.GetName(), o.Owner ? "player " + std::to_string(o.Owner) : "server", Text("%.2f KB/s", o.KBs),
				o.KBs / std::max(objects.front().KBs, 0.01f), UpColor()) && OnSelect) OnSelect(entity);
			ImGui::PopID();
		}
		ImGui::PopStyleVar();
		UI::EndPropertyCard();
	}

	// ============================================================================
	// The network
	// ============================================================================

	void MultiplayerPanel::DrawNetwork() {
		using namespace UI;
		NetSession::Settings& s = NetSession::GetSettings();
		if (NetSession::IsServer() && BeginPropertyCard("Limits", { .Symbol = Icon::Lock })) {
			PropertyFloat("To Each Player (KB/s)", s.MaxKBs, 1.0f, 0.0f, 100000.0f, "0: no limit. What does not fit goes later, the important and near things first");
			PropertyFloat("Tick Rate (Hz)", s.TickRate, 0.5f, 5.0f, 120.0f, "States in a second. The players that join get it from the server: change it before they do");
			EndPropertyCard();
		}
		WorseNetwork(s.SimulatedLatencyMs, s.SimulatedJitterMs, s.SimulatedLossPercent, "More time that what arrives here takes");
	}

}
