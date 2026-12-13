#include "stpch.h"
#include "LinkStrokeTool.h"

#include "UI/Graph/Operations/LinkGeometry.h"
#include "UI/Graph/Operations/NodeWrangler.h"

#include <imgui_node_editor.h>

#include <algorithm>

namespace ed = ax::NodeEditor;

namespace Lunex::UI {

	using namespace Graph;

	void LinkStrokeTool::Update(NodeGraph& graph, CanvasState& state, bool& changed) {
		const ImGuiIO& io = ImGui::GetIO();
		const ImVec2 mouse = state.Mouse;
		m_Screen.clear();

		if (state.Hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && (io.KeyCtrl || io.KeyShift) && !io.KeyAlt && !state.Grabbing) {
			m_Mode = io.KeyCtrl ? Mode::Knife : Mode::Reroute;
			m_Points = { mouse };
		}
		state.Stroking = m_Mode != Mode::None;
		if (m_Mode == Mode::None) return;

		state.SuppressContextMenu = true;
		if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
			const ImVec2 last = m_Points.back();
			if ((mouse.x - last.x) * (mouse.x - last.x) + (mouse.y - last.y) * (mouse.y - last.y) > 16.0f) m_Points.push_back(mouse);
			for (const auto& p : m_Points) m_Screen.push_back(ed::CanvasToScreen(p));
			m_Screen.push_back(ed::CanvasToScreen(mouse));
			m_ScreenMode = m_Mode;
			return;
		}

		// Released: apply to the crossed links
		m_Points.push_back(mouse);
		const std::vector<Hit> hits = FindCrossedLinks(graph, state);
		if (m_Mode == Mode::Knife ? Cut(graph, hits) : AddReroutes(graph, hits)) changed = true;
		m_Mode = Mode::None;
		m_Points.clear();
		state.Stroking = false;
	}

	std::vector<LinkStrokeTool::Hit> LinkStrokeTool::FindCrossedLinks(const NodeGraph& graph, const CanvasState& state) const {
		std::vector<Hit> hits;
		std::vector<ImVec2> curve;
		for (const auto& link : graph.GetLinks()) {
			state.LinkCurve(link, curve);
			ImVec2 at;
			if (LinkGeometry::PolylinesCross(curve, m_Points, &at)) hits.push_back({ link.LinkID, link.FromPin, link.ToPin, at });
		}
		return hits;
	}

	bool LinkStrokeTool::Cut(NodeGraph& graph, const std::vector<Hit>& hits) {
		bool any = false;
		for (const auto& h : hits) if (graph.RemoveLink(h.LinkID)) any = true;
		return any;
	}

	bool LinkStrokeTool::AddReroutes(NodeGraph& graph, const std::vector<Hit>& hits) {
		// One reroute per source socket, at the mean of its crossings
		std::vector<std::pair<ID, std::vector<const Hit*>>> bySource;
		for (const auto& h : hits) {
			auto it = std::find_if(bySource.begin(), bySource.end(), [&](const auto& s) { return s.first == h.From; });
			if (it == bySource.end()) bySource.push_back({ h.From, { &h } });
			else it->second.push_back(&h);
		}
		bool any = false;
		for (const auto& [from, group] : bySource) {
			ImVec2 at(0.0f, 0.0f);
			std::vector<ID> targets;
			for (const Hit* h : group) { at.x += h->At.x; at.y += h->At.y; targets.push_back(h->To); }
			at.x /= static_cast<float>(group.size());
			at.y /= static_cast<float>(group.size());
			const ImVec2 corner(at.x - 8.0f, at.y - 8.0f);
			if (const ID reroute = NodeWrangler::AddReroute(graph, from, targets, { corner.x, corner.y })) {
				ed::SetNodePosition(ed::NodeId(reroute), corner);
				any = true;
			}
		}
		return any;
	}

	void LinkStrokeTool::DrawOverlay(ImDrawList& dl) const {
		if (m_Screen.size() < 2) return;
		const ImU32 col = m_ScreenMode == Mode::Knife ? IM_COL32(255, 80, 80, 230) : IM_COL32(120, 200, 255, 230);
		for (size_t i = 1; i < m_Screen.size(); i++) {
			// Dashed like Blender's knife
			if ((i / 2) % 2 == 0) dl.AddLine(m_Screen[i - 1], m_Screen[i], col, 2.0f);
		}
	}

}
