#include "stpch.h"
#include "LinkDragTool.h"
#include "UI/Graph/Canvas/AddNodeMenu.h"

#include "UI/Graph/NodeGraphStyle.h"

#include <imgui_node_editor.h>

#include <algorithm>
#include <cmath>

namespace ed = ax::NodeEditor;

namespace Lunex::UI {

	using namespace Graph;

	void LinkDragTool::Update(NodeGraph& graph, CanvasState& state, bool& changed) {
		const ImVec4 dragColor = m_DetachSource ? ImVec4(0, 0, 0, 0) : ImVec4(0.85f, 0.85f, 0.85f, 1.0f);
		const bool creating = ed::BeginCreate(dragColor, 2.2f);
		if (creating) {
			ed::PinId a, b, start;
			const bool hasLink = ed::QueryNewLink(&a, &b);
			const bool hasNode = !hasLink && ed::QueryNewNode(&start);
			const ID startPin = hasLink ? a.Get() : (hasNode ? start.Get() : 0);

			// First frame of the drag: grabbing a connected input carries its link (Blender)
			if (!state.CreatingLink && startPin) {
				state.CreatingLink = true;
				m_StartPin = startPin;
				const Pin* sp = graph.FindPin(startPin);
				if (sp && sp->Kind == PinKind::Input) {
					if (const Link* l = graph.GetLinkInto(startPin)) {
						m_DetachSource = l->FromPin;
						graph.RemoveLink(l->LinkID);
						changed = true;
					}
				}
			}

			if (hasLink && a && b) {
				const ID target = b.Get();
				if (m_DetachSource) {
					// Re-route the carried link to the hovered input (or keep it on a new source)
					const Pin* tp = graph.FindPin(target);
					const bool ok = tp && ((tp->Kind == PinKind::Input && graph.CanConnect(m_DetachSource, target)) ||
						(tp->Kind == PinKind::Output && graph.CanConnect(target, m_StartPin)));
					if (ok) {
						if (ed::AcceptNewItem(ImVec4(0.4f, 0.9f, 0.4f, 1.0f), 2.5f)) {
							if (tp->Kind == PinKind::Input) graph.Connect(m_DetachSource, target);
							else graph.Connect(target, m_StartPin);
							changed = true;
						}
					}
					else {
						ed::RejectNewItem(ImVec4(0.9f, 0.3f, 0.3f, 1.0f), 2.0f);
					}
				}
				else if (graph.CanConnect(a.Get(), b.Get())) {
					if (ed::AcceptNewItem(ImVec4(0.4f, 0.9f, 0.4f, 1.0f), 2.5f)) {
						if (graph.Connect(a.Get(), b.Get())) changed = true;
					}
				}
				else {
					ed::RejectNewItem(ImVec4(0.9f, 0.3f, 0.3f, 1.0f), 2.0f);
				}
			}
			else if (hasNode && start && !m_DetachSource) {
				// Released on empty space: add menu, the new node gets connected
				if (ed::AcceptNewItem()) m_AddMenu.Open(ImGui::GetMousePos(), start.Get());
			}

			DrawCarriedLink(graph, state);
			ed::EndCreate();
		}

		if (!creating && state.CreatingLink) {
			state.CreatingLink = false;
			m_StartPin = 0;
			m_DetachSource = 0;
		}
	}

	void LinkDragTool::DrawCarriedLink(const NodeGraph& graph, const CanvasState& state) const {
		// From its source socket to the mouse (the editor draws nothing for it)
		if (!m_DetachSource) return;
		auto it = state.SocketPos.find(m_DetachSource);
		const Pin* src = graph.FindPin(m_DetachSource);
		if (it == state.SocketPos.end() || !src) return;
		const ImVec2 p0 = it->second, p1 = ImGui::GetMousePos();
		const float dx = std::max(40.0f, std::abs(p1.x - p0.x) * 0.5f);
		ImGui::GetWindowDrawList()->AddBezierCubic(p0, ImVec2(p0.x + dx, p0.y), ImVec2(p1.x - dx, p1.y), p1,
			ToU32(PinTypeColor(src->Type)), 2.2f);
	}

}
