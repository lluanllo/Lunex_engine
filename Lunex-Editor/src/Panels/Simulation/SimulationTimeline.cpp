#include "stpch.h"
#include "SimulationPanel.h"

#include "Simulation/SimAsset.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/LunexUI.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

// Playing, and when each emitter and shock wave feeds

namespace Lunex {

	using namespace Graph;
	using UI::Icon;

	namespace {
		// An input that is not linked: its value can be dragged
		Pin* Own(NodeGraph& graph, Node& node, const char* name) {
			Pin* pin = node.FindInput(name);
			return pin && !graph.GetLinkInto(pin->PinID) ? pin : nullptr;
		}
		float Of(const Node& node, const char* name) {
			const Pin* pin = node.FindInput(name);
			return pin ? pin->DefaultValue.x : 0.0f;
		}
		bool HasTiming(const Node& node) { return node.TypeName == "Sim.Emitter" || node.TypeName == "Sim.Shock"; }
	}

	void SimulationPanel::DrawTimeline() {
		NodeGraph& graph = *m_Asset->Graph;
		Node* output = graph.FindNodeByType("Sim.Output");
		const float duration = output ? Of(*output, "Duration") : 0.0f;

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 5));
		ImGui::BeginChild("##timeline", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
		const float side = ImGui::GetFrameHeight();
		const auto button = [&](const char* id, Icon icon, const char* tooltip) {
			const bool pressed = UI::IconButton(id, icon, { .Size = side, .Tooltip = tooltip });
			ImGui::SameLine(0, 4);
			return pressed;
		};
		if (button("##play", m_Stage->IsPlaying() ? Icon::Pause : Icon::Play, "Play or pause (Space)")) m_Stage->IsPlaying() ? m_Stage->Pause() : m_Stage->Play();
		if (button("##stop", Icon::Stop, "Back to the start, empty")) m_Stage->Stop();
		if (button("##restart", Icon::JumpStart, "Start again (R)")) { m_Stage->Restart(); m_Stage->Play(); }
		if (button("##step", Icon::NextKey, "One moment further")) m_Stage->StepFrame();
		if (output) {
			bool loop = output->Properties["Loop"] == "1";
			if (UI::IconButton("##loop", Icon::Loop, { .Size = side, .Selected = loop, .Tooltip = "Start again when the duration is over" })) {
				output->Properties["Loop"] = loop ? "0" : "1";
				graph.Touch();
			}
			ImGui::SameLine(0, 10);
		}
		ImGui::SetNextItemWidth(100.0f);
		UI::SliderFloat("##speed", &m_Stage->Speed, 0.1f, 2.0f, "Speed %.1fx");
		ImGui::SameLine(0, 10);
		ImGui::AlignTextToFramePadding();
		if (m_Stage->RunningTo() >= 0.0f) ImGui::TextColored(UI::Colors::Primary().ToImVec4(), "Running to %.1f s", m_Stage->RunningTo());
		else ImGui::TextDisabled("%.2f s", m_Stage->Time());

		// ---- The bars ----
		float seconds = std::max(4.0f, duration);
		for (const Node& node : graph.GetNodes())
			if (HasTiming(node)) seconds = std::max(seconds, Of(node, "Start") + Of(node, "Duration") + 0.5f);
		if (m_Bar) seconds = m_BarSeconds;   // (it would run away from the mouse)

		const float names = 90.0f, width = std::max(ImGui::GetContentRegionAvail().x - names, 50.0f), scale = width / seconds;
		const ImVec2 ruler = ImGui::GetCursorScreenPos();
		const float left = ruler.x + names;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		ImGui::SetCursorScreenPos(ImVec2(left, ruler.y));
		ImGui::InvisibleButton("##ruler", ImVec2(width, 18.0f));
		if (ImGui::IsItemActivated()) m_Stage->RunTo((ImGui::GetMousePos().x - left) / scale);
		ImGui::SetItemTooltip("Click to see that moment. Gas cannot go back: an earlier one is simulated again from the start");
		dl->AddRectFilled(ImVec2(left, ruler.y), ImVec2(left + width, ruler.y + 18.0f), UI::Colors::BgDark().ToImU32(), 3.0f);
		const float every = seconds > 20.0f ? 5.0f : seconds > 8.0f ? 2.0f : 1.0f;
		for (float t = 0.0f; t <= seconds; t += every) {
			char text[16];
			std::snprintf(text, sizeof(text), "%.0f", t);
			dl->AddLine(ImVec2(left + t * scale, ruler.y + 12.0f), ImVec2(left + t * scale, ruler.y + 18.0f), UI::Colors::TextMuted().ToImU32());
			dl->AddText(ImVec2(left + t * scale + 2.0f, ruler.y + 1.0f), UI::Colors::TextMuted().ToImU32(), text);
		}
		if (duration > 0.0f) dl->AddLine(ImVec2(left + duration * scale, ruler.y), ImVec2(left + duration * scale, ruler.y + 18.0f), UI::Colors::Primary().ToImU32(), 2.0f);

		int row = 0;
		for (Node& node : graph.GetNodes()) {
			if (!HasTiming(node)) continue;
			const bool shock = node.TypeName == "Sim.Shock";
			const ImVec2 at = ImGui::GetCursorScreenPos();
			const float start = Of(node, "Start"), length = shock ? 0.15f : Of(node, "Duration"), repeat = Of(node, "Repeat");
			const float end = length > 0.0f ? start + length : seconds;
			const ImU32 color = ImGui::GetColorU32(ImColor::HSV(std::fmod(0.07f + row * 0.17f, 1.0f), 0.65f, 0.85f).Value);
			dl->AddText(ImVec2(at.x, at.y + 1.0f), UI::Colors::TextMuted().ToImU32(), node.Title.c_str());
			const auto bar = [&](float a, float b, ImU32 fill) {
				a = std::clamp(a, 0.0f, seconds); b = std::clamp(b, 0.0f, seconds);
				if (b > a) dl->AddRectFilled(ImVec2(left + a * scale, at.y + 2.0f), ImVec2(left + std::max(b * scale, a * scale + 4.0f), at.y + 14.0f), fill, 3.0f);
			};
			bar(start, end, color);
			if (repeat > 0.0f && (length > 0.0f))
				for (float from = start + std::max(repeat, length); from < seconds; from += std::max(repeat, length)) bar(from, from + length, (color & 0x00FFFFFF) | 0x60000000);

			ImGui::SetCursorScreenPos(ImVec2(left, at.y));
			ImGui::PushID(static_cast<int>(node.NodeID));
			ImGui::InvisibleButton("##bar", ImVec2(width, 16.0f));
			const float mouse = (ImGui::GetMousePos().x - left) / scale;
			const bool onEnd = !shock && std::abs(mouse - end) * scale < 7.0f;
			if (ImGui::IsItemHovered() && onEnd) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
			if (ImGui::IsItemActivated() && (onEnd || (mouse >= start && mouse <= end))) {
				m_Bar = node.NodeID;
				m_BarEnd = onEnd;
				m_BarSeconds = seconds;
			}
			if (m_Bar == node.NodeID) {
				const float moved = ImGui::GetIO().MouseDelta.x / scale;
				Pin* pin = Own(graph, node, m_BarEnd ? "Duration" : "Start");
				if (pin && moved != 0.0f) {
					// (one that never ended gets the end the mouse is at)
					if (m_BarEnd) pin->DefaultValue = glm::vec4(std::max(mouse - start, 0.05f));
					else pin->DefaultValue = glm::vec4(std::clamp(pin->DefaultValue.x + moved, 0.0f, 60.0f));
					graph.Touch();
				}
				if (!ImGui::IsItemActive()) m_Bar = 0;
			}
			ImGui::PopID();
			row++;
		}

		const float x = left + std::min(m_Stage->Time(), seconds) * scale;
		dl->AddLine(ImVec2(x, ruler.y), ImVec2(x, std::max(ImGui::GetCursorScreenPos().y, ruler.y + 18.0f)), IM_COL32(255, 255, 255, 220), 1.5f);
		ImGui::EndChild();
		ImGui::PopStyleVar();
	}

}
