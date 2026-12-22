#include "stpch.h"
#include "NodeRenderer.h"
#include "GroupNavigator.h"

#include "UI/Controls/ValueSlider.h"
#include "UI/Graph/NodeGraphStyle.h"
#include "UI/Graph/Operations/NodeWrangler.h"

#include <imgui_node_editor.h>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <tuple>

namespace ed = ax::NodeEditor;

namespace Lunex::UI {

	using namespace Graph;
	using NodeWrangler::IsPinVisible;

	namespace {
		constexpr float kSocketRadius = 5.0f;
		constexpr float kMargin = 10.0f;
		constexpr const char* kWidthKey = "__width";   // node property set by resizing
		constexpr float kMinWidth = 90.0f, kMaxWidth = 900.0f;

		bool PropertyIs(const Node& node, const char* key, const char* value) {
			auto it = node.Properties.find(key);
			return it != node.Properties.end() && it->second == value;
		}
	}

	void NodeRenderer::BeginFrame(const NodeGraph& graph) {
		m_Linked.clear();
		for (const auto& l : graph.GetLinks()) { m_Linked.insert(l.FromPin); m_Linked.insert(l.ToPin); }
	}

	float NodeRenderer::NodeWidth(const Node& node, const NodeTypeInfo* info) const {
		// Width set by dragging the node edges, else the one of the type
		if (auto it = node.Properties.find(kWidthKey); it != node.Properties.end())
			return std::clamp(static_cast<float>(std::atof(it->second.c_str())), kMinWidth, kMaxWidth);
		return (info && info->Width > 0.0f) ? info->Width : 160.0f;
	}

	// ============================================================================
	// NODE
	// ============================================================================

	void NodeRenderer::Draw(NodeGraph& graph, Node& node, bool& changed) {
		if (node.IsReroute()) {
			DrawReroute(node);
			return;
		}
		Layout layout;
		layout.Info = NodeWrangler::InfoOf(graph, node);
		layout.Width = NodeWidth(node, layout.Info);
		layout.Inner = layout.Width - 2.0f * kMargin;
		layout.RowHeight = ImGui::GetFrameHeight() + 2.0f;
		layout.HideUnused = PropertyIs(node, "__hide", "1");

		ed::BeginNode(ed::NodeId(node.NodeID));
		ImGui::PushID(static_cast<int>(node.NodeID));
		layout.Origin = ImGui::GetCursorScreenPos();

		DrawHeader(graph, node, layout);
		DrawOutputs(node, layout);
		DrawProperties(node, layout, changed);
		DrawCustomBody(node, layout, changed);
		DrawInputs(node, layout, changed);
		DrawResizeEdges(node, layout, changed);

		ImGui::Dummy(ImVec2(layout.Width, 6.0f));
		ImGui::PopID();
		ed::EndNode();

		DrawDecorations(node, layout);
	}

	void NodeRenderer::DrawHeader(NodeGraph& graph, Node& node, Layout& layout) {
		const ImVec2 origin = layout.Origin;
		ImGui::Dummy(ImVec2(layout.Width, 2.0f));
		ImGui::SetCursorScreenPos(ImVec2(origin.x + kMargin, origin.y + 4.0f));
		ImGui::TextUnformatted(node.Title.c_str());
		layout.HeaderBottom = ImGui::GetItemRectMax().y + 4.0f;
		if (node.IsGroup() && m_Config.EnableGroups) DrawGroupButtons(graph, node, layout);
		ImGui::SetCursorScreenPos(ImVec2(origin.x, layout.HeaderBottom + 4.0f));
	}

	void NodeRenderer::DrawGroupButtons(NodeGraph& graph, Node& node, const Layout& layout) {
		const ImVec2 origin = layout.Origin;
		const float size = ImGui::GetTextLineHeight() + 2.0f;
		float x = origin.x + layout.Width - 6.0f;
		auto button = [&](const char* id, const char* tip) {
			x -= size + 2.0f;
			const ImVec2 p(x, origin.y + 3.0f);
			ImGui::SetCursorScreenPos(p);
			const bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size));
			const bool hov = ImGui::IsItemHovered();
			if (hov) {
				ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + size, p.y + size), IM_COL32(255, 255, 255, 40), 3.0f);
				ed::Suspend();
				ImGui::SetTooltip("%s", tip);
				ed::Resume();
			}
			return std::tuple(pressed, p, ToU32(hov ? ImVec4(1, 1, 1, 1) : ImVec4(0.86f, 0.9f, 0.88f, 0.9f)));
		};
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const float u = size / 16.0f;
		{
			// Two overlapping sheets: open
			const auto [pressed, p, col] = button("##opengroup", "Open group (Tab or double-click)");
			dl->AddRect(ImVec2(p.x + 3 * u, p.y + 6 * u), ImVec2(p.x + 10 * u, p.y + 13 * u), col, 1.0f, 0, 1.2f);
			dl->AddLine(ImVec2(p.x + 8 * u, p.y + 8 * u), ImVec2(p.x + 13 * u, p.y + 3 * u), col, 1.4f);
			dl->AddLine(ImVec2(p.x + 9 * u, p.y + 3 * u), ImVec2(p.x + 13 * u, p.y + 3 * u), col, 1.4f);
			dl->AddLine(ImVec2(p.x + 13 * u, p.y + 3 * u), ImVec2(p.x + 13 * u, p.y + 7 * u), col, 1.4f);
			if (pressed) m_Groups.RequestEnter(node.NodeID);
		}
		if (m_Config.OnSaveGroup) {
			// Floppy disk: save
			const auto [pressed, p, col] = button("##savegroup", "Save the group to reuse it (project or global library)");
			dl->AddRect(ImVec2(p.x + 3 * u, p.y + 3 * u), ImVec2(p.x + 13 * u, p.y + 13 * u), col, 1.5f, 0, 1.2f);
			dl->AddRectFilled(ImVec2(p.x + 5.5f * u, p.y + 3 * u), ImVec2(p.x + 10.5f * u, p.y + 6.5f * u), col);
			dl->AddRect(ImVec2(p.x + 5 * u, p.y + 9 * u), ImVec2(p.x + 11 * u, p.y + 13 * u), col, 0.0f, 0, 1.0f);
			if (pressed) m_Config.OnSaveGroup(graph, node.NodeID);
		}
	}

	void NodeRenderer::DrawOutputs(Node& node, const Layout& layout) {
		// Top of the node, right aligned
		const ImVec2 origin = layout.Origin;
		for (auto& pin : node.Outputs) {
			if (!IsPinVisible(layout.Info, node, pin)) continue;
			if (layout.HideUnused && !IsLinked(pin.PinID)) continue;
			const float y = ImGui::GetCursorScreenPos().y;
			const char* name = pin.DisplayName().c_str();
			const float tw = ImGui::CalcTextSize(name).x;
			ImGui::SetCursorScreenPos(ImVec2(origin.x + layout.Width - kMargin - tw, y + (layout.RowHeight - ImGui::GetTextLineHeight()) * 0.5f));
			ImGui::TextUnformatted(name);
			ImGui::SetCursorScreenPos(ImVec2(origin.x, y));
			SocketRow(pin, true, y, layout);
			ImGui::SetCursorScreenPos(ImVec2(origin.x, y + layout.RowHeight));
		}
	}

	void NodeRenderer::DrawProperties(Node& node, const Layout& layout, bool& changed) {
		const ImVec2 origin = layout.Origin;
		if (const NodeTypeInfo* info = layout.Info; info && !info->PropertiesInDetails) {
			// Drop-downs (Math operation, blend mode...)
			for (const auto& e : info->Enums) DrawEnum(node, e.Key, e.Options, layout);
			// Numeric node properties (Blender properties that are not sockets: brick offset, magic depth...)
			for (const auto& num : info->Numbers) {
				ImGui::SetCursorScreenPos(ImVec2(origin.x + kMargin, ImGui::GetCursorScreenPos().y + 2.0f));
				auto it = node.Properties.find(num.Key);
				float v = it != node.Properties.end() ? static_cast<float>(std::atof(it->second.c_str())) : num.Min;
				ImGui::PushID(num.Key.c_str());
				if (ValueSlider("##num", num.Key.c_str(), &v, num.Min, num.Max, layout.Inner, num.IsInt)) {
					v = std::clamp(v, num.Min, num.Max > num.Min ? num.Max : v);
					char buf[32];
					if (num.IsInt) snprintf(buf, sizeof(buf), "%d", static_cast<int>(std::round(v)));
					else snprintf(buf, sizeof(buf), "%g", v);
					node.Properties[num.Key] = buf;
					changed = true;
				}
				ImGui::PopID();
				ImGui::SetCursorScreenPos(ImVec2(origin.x, ImGui::GetCursorScreenPos().y));
			}
			// Toggles
			for (const auto& key : info->Toggles) {
				ImGui::SetCursorScreenPos(ImVec2(origin.x + kMargin, ImGui::GetCursorScreenPos().y + 2.0f));
				// Read without inserting: drawing a node must not change it (undo would record it)
				const auto found = node.Properties.find(key);
				bool v = found != node.Properties.end() && found->second == "1";
				ImGui::PushID(key.c_str());
				if (ImGui::Checkbox(key.c_str(), &v)) { node.Properties[key] = v ? "1" : "0"; changed = true; }
				ImGui::PopID();
				ImGui::SetCursorScreenPos(ImVec2(origin.x, ImGui::GetCursorScreenPos().y));
			}
		}

		// Exposed parameter name (Value / RGB nodes)
		if (auto it = node.Properties.find("Name"); it != node.Properties.end()) {
			ImGui::SetCursorScreenPos(ImVec2(origin.x + kMargin, ImGui::GetCursorScreenPos().y + 2.0f));
			char buf[64];
			strncpy_s(buf, it->second.c_str(), sizeof(buf) - 1);
			ImGui::SetNextItemWidth(layout.Inner);
			if (ImGui::InputTextWithHint("##pname", "parameter name", buf, sizeof(buf))) { it->second = buf; changed = true; }
			ImGui::SetCursorScreenPos(ImVec2(origin.x, ImGui::GetCursorScreenPos().y));
		}
	}

	void NodeRenderer::DrawEnum(Node& node, const std::string& key, const std::vector<std::string>& options, const Layout& layout) {
		// A button that looks like a drop-down; the list opens in a popup (none can open inside the canvas)
		const ImVec2 origin = layout.Origin;
		const float y = ImGui::GetCursorScreenPos().y + 2.0f;
		ImGui::SetCursorScreenPos(ImVec2(origin.x + kMargin, y));
		auto found = node.Properties.find(key);
		const std::string current = (found != node.Properties.end() && !found->second.empty()) ? found->second : (options.empty() ? "" : options[0]);
		ImGui::PushID(key.c_str());
		const ImVec2 p = ImGui::GetCursorScreenPos();
		const float h = ImGui::GetFrameHeight();
		const float w = layout.Inner;
		if (ImGui::InvisibleButton("##enum", ImVec2(w, h))) {
			m_State.RequestPopup([nodeID = node.NodeID, key, options](NodeGraph& g) {
				Node* n = g.FindNode(nodeID);
				if (!n) return false;
				bool picked = false;
				ImGui::TextDisabled("%s", key.c_str());
				ImGui::Separator();
				const bool tall = options.size() > 14;
				if (tall) ImGui::BeginChild("##opts", ImVec2(380.0f, 340.0f));
				int col = 0;
				for (const auto& o : options) {
					if (tall) {
						if (col > 0) ImGui::SameLine(190.0f * col);
						ImGui::SetNextItemWidth(180.0f);
					}
					if (ImGui::Selectable(o.c_str(), n->Properties.count(key) && n->Properties.at(key) == o, 0, ImVec2(tall ? 180.0f : 0.0f, 0.0f))) {
						n->Properties[key] = o;
						picked = true;
						ImGui::CloseCurrentPopup();
					}
					if (tall) col = (col + 1) % 2;
				}
				if (tall) ImGui::EndChild();
				return picked;
			});
		}
		const bool hov = ImGui::IsItemHovered();
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ToU32(hov ? ImVec4(0.30f, 0.30f, 0.30f, 1) : ImVec4(0.16f, 0.16f, 0.16f, 1)), 4.0f);
		dl->AddText(ImVec2(p.x + 6, p.y + (h - ImGui::GetTextLineHeight()) * 0.5f), ToU32(ImVec4(0.9f, 0.9f, 0.9f, 1)), current.c_str());
		const float ax = p.x + w - 12.0f, ay = p.y + h * 0.5f;
		dl->AddTriangleFilled(ImVec2(ax - 3, ay - 2), ImVec2(ax + 3, ay - 2), ImVec2(ax, ay + 2), ToU32(ImVec4(0.8f, 0.8f, 0.8f, 1)));
		ImGui::PopID();
		ImGui::SetCursorScreenPos(ImVec2(origin.x, y + h + 2.0f));
	}

	void NodeRenderer::DrawCustomBody(Node& node, const Layout& layout, bool& changed) {
		if (!m_Config.DrawNodeBody) return;
		const ImVec2 origin = layout.Origin;
		ImGui::SetCursorScreenPos(ImVec2(origin.x + kMargin, ImGui::GetCursorScreenPos().y + 2.0f));
		ImGui::BeginGroup();
		ImGui::PushItemWidth(layout.Inner);
		if (m_Config.DrawNodeBody(node)) changed = true;
		ImGui::PopItemWidth();
		ImGui::EndGroup();
		ImGui::SetCursorScreenPos(ImVec2(origin.x, ImGui::GetCursorScreenPos().y));
	}

	void NodeRenderer::DrawInputs(Node& node, const Layout& layout, bool& changed) {
		// Grouped in collapsible panels like Blender's Principled BSDF
		const ImVec2 origin = layout.Origin;
		const float rowH = layout.RowHeight;
		std::string currentPanel;
		bool panelOpen = true;
		for (auto& pin : node.Inputs) {
			if (!IsPinVisible(layout.Info, node, pin)) continue;
			const bool isLinked = IsLinked(pin.PinID);
			if (layout.HideUnused && !isLinked) continue;
			if (pin.Panel != currentPanel) {
				currentPanel = pin.Panel;
				panelOpen = true;
				if (!currentPanel.empty() && DrawPanelHeader(node, currentPanel, layout, panelOpen)) changed = true;
			}
			// Collapsed panel: only linked sockets stay (their links need somewhere to attach)
			if (!panelOpen && !isLinked) continue;
			const float y = ImGui::GetCursorScreenPos().y;
			SocketRow(pin, false, y, layout);
			ImGui::SetCursorScreenPos(ImVec2(origin.x + kMargin, y + 1.0f));
			ImGui::PushID(static_cast<int>(pin.PinID));
			const bool editable = !isLinked && !pin.HideValue && pin.Type != PinType::Shader && pin.Type != PinType::Flow &&
				pin.Type != PinType::Entity && pin.Type != PinType::Any;
			if (editable) {
				ImGui::BeginGroup();   // keeps multi-row editors (vectors) indented
				if (DrawInputValue(node, pin, layout.Inner)) changed = true;
				ImGui::EndGroup();
			}
			else {
				ImGui::SetCursorScreenPos(ImVec2(origin.x + kMargin, y + (rowH - ImGui::GetTextLineHeight()) * 0.5f));
				ImGui::TextUnformatted(pin.DisplayName().c_str());
			}
			ImGui::PopID();
			const float next = std::max(ImGui::GetCursorScreenPos().y, y + rowH);
			ImGui::SetCursorScreenPos(ImVec2(origin.x, next));
		}
	}

	bool NodeRenderer::DrawPanelHeader(Node& node, const std::string& panel, const Layout& layout, bool& open) {
		// Open state lives in the node ("__panel_<name>" = "1"), closed by default
		const ImVec2 origin = layout.Origin;
		const float W = layout.Width, rowH = layout.RowHeight;
		const std::string key = "__panel_" + panel;
		auto it = node.Properties.find(key);
		open = it != node.Properties.end() && it->second == "1";
		bool changed = false;
		const float y = ImGui::GetCursorScreenPos().y + 1.0f;
		ImGui::SetCursorScreenPos(ImVec2(origin.x + 4.0f, y));
		ImGui::PushID(key.c_str());
		if (ImGui::InvisibleButton("##panel", ImVec2(W - 8.0f, rowH - 2.0f))) {
			node.Properties[key] = open ? "0" : "1";
			open = !open;
			changed = true;
		}
		const bool hov = ImGui::IsItemHovered();
		ImGui::PopID();
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 a0(origin.x + 4.0f, y), a1(origin.x + W - 4.0f, y + rowH - 2.0f);
		dl->AddRectFilled(a0, a1, ToU32(hov ? ImVec4(0.27f, 0.27f, 0.27f, 1) : ImVec4(0.22f, 0.22f, 0.22f, 1)), 3.0f);
		const float cy = y + (rowH - 2.0f) * 0.5f, cx = origin.x + 13.0f;
		const ImU32 arrow = ToU32(ImVec4(0.85f, 0.85f, 0.85f, 1));
		if (open) dl->AddTriangleFilled(ImVec2(cx - 4, cy - 2), ImVec2(cx + 4, cy - 2), ImVec2(cx, cy + 3), arrow);
		else dl->AddTriangleFilled(ImVec2(cx - 2, cy - 4), ImVec2(cx - 2, cy + 4), ImVec2(cx + 3, cy), arrow);
		dl->AddText(ImVec2(origin.x + 22.0f, cy - ImGui::GetTextLineHeight() * 0.5f), ToU32(ImVec4(0.9f, 0.9f, 0.9f, 1)), panel.c_str());
		ImGui::SetCursorScreenPos(ImVec2(origin.x, y + rowH));
		return changed;
	}

	void NodeRenderer::DrawResizeEdges(Node& node, const Layout& layout, bool& changed) {
		// Drag a side edge to resize, double click for the default width
		const ImVec2 origin = layout.Origin;
		const float W = layout.Width;
		const float bottom = ImGui::GetCursorScreenPos().y + 6.0f;
		for (int side = 0; side < 2; side++) {
			const bool mine = m_State.ResizeNode == node.NodeID;
			const bool busy = m_State.ResizeNode || m_State.CreatingLink || m_State.Grabbing || m_State.BoxSelecting || ed::GetHoveredPin();
			if (!mine && busy) continue;
			const ImVec2 back = ImGui::GetCursorScreenPos();
			ImGui::SetCursorScreenPos(ImVec2(side ? origin.x + W - 9.0f : origin.x, origin.y));
			ImGui::InvisibleButton(side ? "##resizeR" : "##resizeL", ImVec2(9.0f, std::max(bottom - origin.y, 1.0f)));
			if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
			const float mouseX = ImGui::GetMousePos().x;
			if (ImGui::IsItemActivated()) { m_State.ResizeNode = node.NodeID; m_ResizeGrab = side ? origin.x + W - mouseX : origin.x - mouseX; }
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
				if (node.Properties.erase(kWidthKey)) changed = true;
			}
			else if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
				const float edge = mouseX + m_ResizeGrab;
				const float w = std::round(std::clamp(side ? edge - origin.x : origin.x + W - edge, kMinWidth, kMaxWidth));
				if (w != W) {
					if (!side) {
						// The left edge moves the node too
						const ImVec2 p = ed::GetNodePosition(ed::NodeId(node.NodeID));
						ed::SetNodePosition(ed::NodeId(node.NodeID), ImVec2(p.x + W - w, p.y));
					}
					node.Properties[kWidthKey] = std::to_string(static_cast<int>(w));
				}
			}
			if (ImGui::IsItemDeactivated()) { m_State.ResizeNode = 0; changed = true; }
			ImGui::SetCursorScreenPos(back);
		}
	}

	void NodeRenderer::DrawDecorations(Node& node, const Layout& layout) {
		// After ed::EndNode: the last item is the node. Drawn on its background layer
		ImDrawList* bg = ed::GetNodeBackgroundDrawList(ed::NodeId(node.NodeID));
		const ImVec2 nmin = ImGui::GetItemRectMin(), nmax = ImGui::GetItemRectMax();
		const auto& style = ed::GetStyle();

		// Header band (behind the content)
		if (ImGui::IsItemVisible()) {
			const NodeTypeInfo* info = layout.Info;
			const ImVec4 color = (info && info->HeaderColor.a > 0.0f)
				? ImVec4(info->HeaderColor.r, info->HeaderColor.g, info->HeaderColor.b, 1.0f)
				: CategoryColor(info ? info->Category : "");
			const float half = style.NodeBorderWidth * 0.5f;
			bg->AddRectFilled(ImVec2(nmin.x + half, nmin.y + half), ImVec2(nmax.x - half, layout.HeaderBottom),
				ToU32(color), style.NodeRounding, ImDrawFlags_RoundCornersTop);
		}

		// Running: glow around the node, its values above
		if (m_Config.GetNodeActivity) if (const float glow = m_Config.GetNodeActivity(node); glow > 0.0f) {
			for (int i = 1; i <= 3; i++)
				bg->AddRect(ImVec2(nmin.x - i, nmin.y - i), ImVec2(nmax.x + i, nmax.y + i), IM_COL32(255, 160, 50, static_cast<int>(glow * 190.0f / i)), style.NodeRounding + i, 0, 1.5f);
		}
		if (std::string badge; m_Config.GetNodeBadge && m_Config.GetNodeBadge(node, badge)) {
			const ImVec2 size = ImGui::CalcTextSize(badge.c_str());
			const ImVec2 a(nmin.x, nmin.y - 10.0f - size.y), b(nmin.x + size.x + 12.0f, nmin.y - 5.0f);
			bg->AddRectFilled(a, b, IM_COL32(18, 20, 22, 235), 4.0f);
			bg->AddRect(a, b, IM_COL32(255, 160, 50, 120), 4.0f);
			bg->AddText(ImVec2(a.x + 6.0f, a.y + 2.0f), IM_COL32(255, 214, 160, 255), badge.c_str());
		}

		// Preview: a square image floating above the node (Blender), not part of its body
		ImTextureID previewTex{};
		ImVec2 uv0, uv1;
		if (m_Config.GetNodePreview && !PropertyIs(node, "__nopreview", "1") && m_Config.GetNodePreview(node, previewTex, uv0, uv1)) {
			const float size = nmax.x - nmin.x;
			const ImVec2 a(nmin.x, nmin.y - 6.0f - size), b(nmax.x, nmin.y - 6.0f);
			bg->AddRectFilled(ImVec2(a.x - 1.0f, a.y - 1.0f), ImVec2(b.x + 1.0f, b.y + 1.0f), IM_COL32(15, 15, 15, 255), 3.0f);
			bg->AddImage(previewTex, a, b, uv0, uv1);
		}
	}

	void NodeRenderer::DrawReroute(Node& node) {
		// A dot on the link: one socket that is both input and output
		const bool linked = !node.Inputs.empty() && IsLinked(node.Inputs[0].PinID);
		ed::PushStyleVar(ed::StyleVar_NodePadding, ImVec4(0, 0, 0, 0));
		ed::PushStyleVar(ed::StyleVar_NodeRounding, 8.0f);
		ed::PushStyleColor(ed::StyleColor_NodeBg, ImVec4(0, 0, 0, 0));
		ed::PushStyleColor(ed::StyleColor_NodeBorder, ImVec4(0, 0, 0, 0));
		ed::BeginNode(ed::NodeId(node.NodeID));
		const ImVec2 o = ImGui::GetCursorScreenPos();
		ImGui::Dummy(ImVec2(16.0f, 16.0f));
		const ImVec2 c(o.x + 8.0f, o.y + 8.0f);
		if (!node.Inputs.empty()) {
			ed::BeginPin(ed::PinId(node.Inputs[0].PinID), ed::PinKind::Input);
			ed::PinPivotRect(c, c);
			ed::PinRect(ImVec2(c.x - 8.0f, c.y - 8.0f), ImVec2(c.x, c.y + 8.0f));
			ed::EndPin();
			m_State.SocketPos[node.Inputs[0].PinID] = c;
		}
		if (!node.Outputs.empty()) {
			ed::BeginPin(ed::PinId(node.Outputs[0].PinID), ed::PinKind::Output);
			ed::PinPivotRect(c, c);
			ed::PinRect(ImVec2(c.x, c.y - 8.0f), ImVec2(c.x + 8.0f, c.y + 8.0f));
			ed::EndPin();
			m_State.SocketPos[node.Outputs[0].PinID] = c;
		}
		const PinType type = node.Inputs.empty() ? PinType::Any : node.Inputs[0].Type;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddCircleFilled(c, 6.0f, ToU32(ImVec4(0.05f, 0.05f, 0.05f, 1.0f)));
		dl->AddCircleFilled(c, 5.0f, ToU32(PinTypeColor(type)));
		if (!linked) dl->AddCircleFilled(c, 2.0f, ToU32(ImVec4(0.05f, 0.05f, 0.05f, 1.0f)));
		ed::EndNode();
		ed::PopStyleColor(2);
		ed::PopStyleVar(2);
	}

	// ============================================================================
	// SOCKETS AND VALUES
	// ============================================================================

	void NodeRenderer::SocketRow(Pin& pin, bool output, float y, const Layout& layout) {
		// The socket sits on the node border, centered on the row
		const ImVec2 c(output ? layout.Origin.x + layout.Width : layout.Origin.x, y + layout.RowHeight * 0.5f - 1.0f);
		m_State.SocketPos[pin.PinID] = c;
		const ImVec2 back = ImGui::GetCursorScreenPos();
		ed::BeginPin(ed::PinId(pin.PinID), output ? ed::PinKind::Output : ed::PinKind::Input);
		ed::PinPivotRect(c, c);
		ed::PinRect(ImVec2(c.x - 8.0f, c.y - 8.0f), ImVec2(c.x + 8.0f, c.y + 8.0f));
		ed::EndPin();
		ImGui::SetCursorScreenPos(back);
		DrawSocket(pin, IsLinked(pin.PinID), c);
	}

	void NodeRenderer::DrawSocket(const Pin& pin, bool connected, const ImVec2& c) {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImU32 col = ToU32(PinTypeColor(pin.Type));
		const ImU32 outline = ToU32(ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
		if (pin.Name == NewSocketPin) {
			// Empty group socket: drag a link onto it to add a socket to the group
			dl->AddCircle(c, kSocketRadius, ToU32(ImVec4(0.75f, 0.75f, 0.75f, 0.9f)), 0, 1.5f);
			return;
		}
		if (pin.Type == PinType::Flow) {
			// Execution pins: arrow
			const float r = kSocketRadius + 1.0f;
			ImVec2 a(c.x - r, c.y - r), b(c.x + r, c.y), d(c.x - r, c.y + r);
			if (connected) dl->AddTriangleFilled(a, b, d, col);
			else dl->AddTriangle(a, b, d, col, 1.5f);
			return;
		}
		if (pin.Type == PinType::Shader) {
			dl->AddCircleFilled(c, kSocketRadius + 1.0f, outline);
			dl->AddCircleFilled(c, kSocketRadius, col);
			if (!connected) dl->AddCircleFilled(c, kSocketRadius * 0.4f, outline);
			return;
		}
		if (pin.Type == PinType::Vec3 || pin.Type == PinType::Vec2) {
			// Vectors: circle with a dot like Blender's "point" socket
			dl->AddCircleFilled(c, kSocketRadius + 1.0f, outline);
			dl->AddCircleFilled(c, kSocketRadius, col);
			if (!connected) dl->AddCircleFilled(c, 1.6f, outline);
			return;
		}
		dl->AddCircleFilled(c, kSocketRadius + 1.0f, outline);
		dl->AddCircleFilled(c, kSocketRadius, col);
	}

	bool NodeRenderer::DrawInputValue(Node& node, Pin& pin, float width) {
		bool changed = false;
		if (m_Config.DrawInputValue && m_Config.DrawInputValue(node, pin, width, changed)) return changed;
		const char* label = pin.DisplayName().c_str();
		switch (pin.Type) {
			case PinType::Float:
				changed = ValueSlider("##v", label, &pin.DefaultValue.x, pin.Range.x, pin.Range.y, width);
				break;
			case PinType::Int:
				changed = ValueSlider("##i", label, &pin.DefaultValue.x, pin.Range.x, pin.Range.y, width, true);
				break;
			case PinType::Bool: {
				bool v = pin.DefaultValue.x != 0.0f;
				if (ImGui::Checkbox(label, &v)) { pin.DefaultValue.x = v ? 1.0f : 0.0f; changed = true; }
				break;
			}
			case PinType::Color:
			case PinType::Texture: {
				const float swatch = std::min(70.0f, width * 0.45f);
				const ImVec2 p = ImGui::GetCursorScreenPos();
				ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + (ImGui::GetFrameHeight() - ImGui::GetTextLineHeight()) * 0.5f));
				ImGui::TextUnformatted(label);
				ImGui::SetCursorScreenPos(ImVec2(p.x + width - swatch, p.y));
				if (ColorField(node.NodeID, pin.PinID, pin.DefaultValue, swatch)) changed = true;
				break;
			}
			case PinType::Vec2:
			case PinType::Vec3: {
				ImGui::TextUnformatted(label);
				const int n = pin.Type == PinType::Vec2 ? 2 : 3;
				static const char* axes[] = { "X", "Y", "Z" };
				for (int i = 0; i < n; i++) {
					ImGui::PushID(i);
					changed |= ValueSlider("##c", axes[i], &pin.DefaultValue[i], pin.Range.x, pin.Range.y, width);
					ImGui::PopID();
				}
				break;
			}
			case PinType::String: {
				char buf[128];
				strncpy_s(buf, pin.StringValue.c_str(), sizeof(buf) - 1);
				ImGui::SetNextItemWidth(width);
				if (ImGui::InputTextWithHint("##s", label, buf, sizeof(buf))) { pin.StringValue = buf; changed = true; }
				break;
			}
			default:
				ImGui::TextUnformatted(label);
				break;
		}
		return changed;
	}

	bool NodeRenderer::ColorField(ID nodeID, ID pinID, glm::vec4& color, float width, float height) {
		const float h = height > 0.0f ? height : ImGui::GetFrameHeight();
		const bool clicked = ImGui::ColorButton("##swatch", ImVec4(color.r, color.g, color.b, color.a),
			ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop, ImVec2(width, h));
		bool dropped = false;
		// Drag a swatch onto another swatch to copy the color (also accepts colors from other panels)
		if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoPreviewTooltip)) {
			ImGui::SetDragDropPayload(IMGUI_PAYLOAD_TYPE_COLOR_4F, glm::value_ptr(color), sizeof(float) * 4);
			m_DraggingColor = true;
			m_DragColor = color;
			ImGui::EndDragDropSource();
		}
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(IMGUI_PAYLOAD_TYPE_COLOR_4F)) {
				std::memcpy(glm::value_ptr(color), p->Data, sizeof(float) * 4);
				dropped = true;
			}
			else if (const ImGuiPayload* p3 = ImGui::AcceptDragDropPayload(IMGUI_PAYLOAD_TYPE_COLOR_3F)) {
				std::memcpy(glm::value_ptr(color), p3->Data, sizeof(float) * 3);
				dropped = true;
			}
			ImGui::EndDragDropTarget();
		}
		if (dropped) return true;
		if (clicked) {
			m_State.RequestPopup([nodeID, pinID](NodeGraph& g) {
				Node* n = g.FindNode(nodeID);
				if (!n) return false;
				glm::vec4* target = &n->Value;
				if (pinID) { Pin* pin = g.FindPin(pinID); if (!pin) return false; target = &pin->DefaultValue; }
				ImGui::SetNextItemWidth(220.0f);
				return ImGui::ColorPicker4("##picker", glm::value_ptr(*target),
					ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_Float);
			});
		}
		return false;
	}

	void NodeRenderer::DrawColorDragPreview(ImDrawList& dl) {
		if (!m_DraggingColor || !ImGui::GetDragDropPayload()) {
			m_DraggingColor = false;
			return;
		}
		const ImVec2 m = ImGui::GetIO().MousePos;
		dl.AddRectFilled(ImVec2(m.x + 12, m.y + 12), ImVec2(m.x + 36, m.y + 30), ToU32(ImVec4(m_DragColor.r, m_DragColor.g, m_DragColor.b, 1.0f)), 3.0f);
		dl.AddRect(ImVec2(m.x + 12, m.y + 12), ImVec2(m.x + 36, m.y + 30), IM_COL32(0, 0, 0, 255), 3.0f);
	}

}
