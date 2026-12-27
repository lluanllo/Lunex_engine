#include "stpch.h"
#include "GraphWorkspace.h"
#include "UI/Controls/UIText.h"

#include "UI/UICore.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Graph/NodeWidgets.h"
#include "UI/Lunexi/Component.h"

#include <imgui.h>
#include <glm/gtc/type_ptr.hpp>

#include <cstdlib>

namespace Lunex::UI {

	using namespace Graph;

	GraphWorkspace::GraphWorkspace(Config config) : m_Config(std::move(config)) {
		m_Editor = std::make_unique<NodeGraphEditor>(m_Config.EditorID.c_str());
		m_Editor->Config.RootName = m_Config.RootName;
		m_Editor->Config.EnableGroups = true;
		m_Library = std::make_unique<NodeGroupLibrary>(*m_Editor,
			NodeGroupLibrary::Config{ "NodeGroups", m_Config.DocumentName, m_Config.OutputType, m_Config.LibraryFilter },
			[this] { return Root(); }, [this] { Changed(); });
	}

	GraphWorkspace::~GraphWorkspace() = default;

	bool GraphWorkspace::Draw(NodeGraph& graph, const char* emptyHint, float& sidebarRatio, const std::function<void()>& sidebarExtra) {
		bool changed = false;
		const float footer = ImGui::GetTextLineHeightWithSpacing() + 6.0f;
		ImGui::BeginChild("##body", ImVec2(0, -footer), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		const std::string splitID = m_Config.EditorID + "Split";
		Layouts::SplitProps split;
		split.ID = splitID.c_str();
		split.Ratio = &sidebarRatio;
		split.MinLeft = 200.0f;
		split.MinRight = 300.0f;
		Slots slots;
		slots.Named["Left"] = [&] {
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));
			ImGui::BeginChild("##sidebar", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
			if (sidebarExtra && m_Config.ExtraFirst) sidebarExtra();
			DrawDetails();
			if (sidebarExtra && !m_Config.ExtraFirst) sidebarExtra();
			ImGui::EndChild();
			ImGui::PopStyleVar();
		};
		slots.Named["Right"] = [&] { changed |= m_Editor->Draw(graph, emptyHint); };
		Layouts::Split(split, slots);
		ImGui::EndChild();
		m_Library->DrawPopups();

		// Shortcut hints (Blender status bar)
		ImGui::SetCursorPos(ImVec2(10.0f, ImGui::GetCursorPosY() + 3.0f));
		ImGui::TextDisabled("%s", m_Config.Hints.c_str());
		return changed;
	}

	bool GraphWorkspace::DrawInterface(NodeGraph& graph) {
		if (!GroupInterface(graph, m_Config.InterfaceTypes)) return false;
		graph.SyncInterfaceNodes();
		return true;
	}

	void GraphWorkspace::DrawDetails() {
		auto root = Root();
		if (!root) return;
		NodeGraph& graph = m_Editor->GetCurrentGraph() ? *m_Editor->GetCurrentGraph() : *root;
		auto commit = [&] {
			graph.Touch();
			if (root.get() != &graph) { root->SyncGroupsDeep(); root->Touch(); }
			Changed();
		};

		// ---- Group interface: sockets of the group node (or the parameters of the root graph) ----
		// Inside a group: its interface. Inside other nodes' graphs (state machines, states) there is none
		const Node* owner = m_Editor->IsInsideGroup() ? root->FindNodeDeep(m_Editor->GetCurrentOwner()) : nullptr;
		const bool inside = owner && owner->IsGroup();
		if (inside || (m_Config.RootInterface && !owner)) {
			ImGui::SeparatorText(inside ? "Group Interface" : "Interface");
			if (DrawInterface(graph)) commit();
			ImGui::Spacing();
		}

		ImGui::SeparatorText("Node");
		Node* node = graph.FindNode(m_Editor->GetSelectedNode());
		if (!node) {
			UI::TextWrapped("Select a node to edit it here.", UI::TextVariant::Muted);
			ImGui::Spacing();
			ImGui::SeparatorText(m_Config.RootName.c_str());
			ImGui::TextDisabled("Nodes: %d   Links: %d", static_cast<int>(graph.GetNodes().size()), static_cast<int>(graph.GetLinks().size()));
			if (!m_Config.Tip.empty()) UI::TextWrapped(m_Config.Tip, UI::TextVariant::Muted);
			return;
		}

		const NodeTypeInfo* info = graph.GetTypeInfo(node->TypeName);
		if (node->IsGroup()) {
			char buf[64];
			strncpy_s(buf, node->Title.c_str(), sizeof(buf) - 1);
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
			if (ImGui::InputText("##groupname", buf, sizeof(buf)) && buf[0]) { node->Title = buf; commit(); }
			UI::TextWrapped("Tab: edit the group   Ctrl+Alt+G: ungroup", UI::TextVariant::Muted);
			if (ImGui::Button("Open group")) m_Editor->EnterGroup(node->NodeID);
			ImGui::SameLine();
			if (ImGui::Button("Save group...")) m_Library->RequestSave(graph, node->NodeID);
		}
		else if (info && info->Renameable) {
			char buf[64];
			strncpy_s(buf, node->Title.c_str(), sizeof(buf) - 1);
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
			if (ImGui::InputText("##nodename", buf, sizeof(buf)) && buf[0]) { node->Title = buf; commit(); }
			if (node->Subgraph && ImGui::Button("Open")) m_Editor->EnterGroup(node->NodeID);
		}
		else ImGui::TextUnformatted(node->Title.c_str());
		if (info && !info->Description.empty()) {
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			ImGui::TextWrapped("%s", info->Description.c_str());
			ImGui::PopStyleColor();
		}
		ImGui::Spacing();

		bool changed = false;
		const float width = ImGui::GetContentRegionAvail().x;
		ImGui::PushID(static_cast<int>(node->NodeID));
		if (info) {
			for (const auto& e : info->Enums) {
				auto found = node->Properties.find(e.Key);
				const std::string value = (found != node->Properties.end() && !found->second.empty()) ? found->second : (e.Options.empty() ? "" : e.Options[0]);
				ImGui::TextDisabled("%s", e.Key.c_str());
				ImGui::SetNextItemWidth(width);
				if (ImGui::BeginCombo(("##" + e.Key).c_str(), value.c_str())) {
					for (const auto& o : e.Options)
						if (ImGui::Selectable(o.c_str(), o == value)) { node->Properties[e.Key] = o; changed = true; }
					ImGui::EndCombo();
				}
			}
			for (const auto& key : info->Toggles) {
				const auto found = node->Properties.find(key);
				bool v = found != node->Properties.end() && found->second == "1";
				if (UI::Checkbox(key.c_str(), &v)) { node->Properties[key] = v ? "1" : "0"; changed = true; }
			}
			for (const auto& num : info->Numbers) {
				auto it = node->Properties.find(num.Key);
				float v = it != node->Properties.end() ? static_cast<float>(std::atof(it->second.c_str())) : num.Min;
				ImGui::PushID(num.Key.c_str());
				if (ValueSlider("##num", num.Key.c_str(), &v, num.Min, num.Max, width, num.IsInt)) {
					char buf[32];
					if (num.IsInt) snprintf(buf, sizeof(buf), "%d", static_cast<int>(std::round(v)));
					else snprintf(buf, sizeof(buf), "%g", v);
					node->Properties[num.Key] = buf;
					changed = true;
				}
				ImGui::PopID();
			}
		}
		if (m_Config.DrawNodeDetails) changed |= m_Config.DrawNodeDetails(*node, width);

		for (auto& pin : node->Inputs) {
			if (graph.GetLinkInto(pin.PinID) || pin.HideValue) continue;
			if (info && info->PinVisible && !info->PinVisible(*node, pin)) continue;
			ImGui::PushID(static_cast<int>(pin.PinID));
			changed |= DrawPinValue(*node, pin, width);
			ImGui::PopID();
		}
		ImGui::PopID();
		if (changed) commit();
	}

	bool GraphWorkspace::DrawPinValue(Node& node, Pin& pin, float width) {
		if (bool changed = false; m_Config.DrawPinValue && m_Config.DrawPinValue(node, pin, width, changed)) return changed;
		switch (pin.Type) {
			case PinType::Float:
				return ValueSlider("##f", pin.DisplayName().c_str(), &pin.DefaultValue.x, pin.Range.x, pin.Range.y, width);
			case PinType::Int:
				return ValueSlider("##i", pin.DisplayName().c_str(), &pin.DefaultValue.x, pin.Range.x, pin.Range.y, width, true);
			case PinType::Bool: {
				bool v = pin.DefaultValue.x != 0.0f;
				if (!UI::Checkbox(pin.DisplayName().c_str(), &v)) return false;
				pin.DefaultValue.x = v ? 1.0f : 0.0f;
				return true;
			}
			case PinType::Color:
			case PinType::Texture:
				ImGui::SetNextItemWidth(width);
				return ImGui::ColorEdit4(pin.DisplayName().c_str(), glm::value_ptr(pin.DefaultValue), ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_Float);
			case PinType::Vec3:
			case PinType::Vec2:
				ImGui::SetNextItemWidth(width);
				return ImGui::DragFloat3(pin.DisplayName().c_str(), glm::value_ptr(pin.DefaultValue), 0.01f);
			case PinType::String: {
				char buf[256];
				strncpy_s(buf, pin.StringValue.c_str(), sizeof(buf) - 1);
				ImGui::SetNextItemWidth(width);
				if (!ImGui::InputTextWithHint("##s", pin.DisplayName().c_str(), buf, sizeof(buf))) return false;
				pin.StringValue = buf;
				return true;
			}
			default:
				return false;
		}
	}

}
