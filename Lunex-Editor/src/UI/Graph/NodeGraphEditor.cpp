#include "stpch.h"
#include "NodeGraphEditor.h"
#include "UI/Controls/ContextMenu.h"

#include "Canvas/Tools/BoxSelectTool.h"
#include "Canvas/Tools/DropOnLinkTool.h"
#include "Canvas/Tools/GrabTool.h"
#include "Canvas/Tools/LazyConnectTool.h"
#include "Canvas/Tools/LinkDragTool.h"
#include "Canvas/Tools/LinkStrokeTool.h"
#include "Operations/NodeWrangler.h"

#include <imgui_internal.h>
#include <imgui_node_editor.h>

#include <algorithm>
#include <cstring>
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"

namespace ed = ax::NodeEditor;

namespace Lunex::UI {

	using namespace Graph;

	// ============================================================================
	// LIFETIME
	// ============================================================================

	NodeGraphEditor::NodeGraphEditor(const std::string& id)
		: m_ID(id), m_Renderer(m_State, Config, m_Groups) {
		ed::Config config;
		config.SettingsName = nullptr;          // layout lives in the asset (node positions)
		config.NavigateButtonIndex = 2;         // middle mouse pans (Blender)
		config.ContextMenuButtonIndex = 1;      // right click: menus
		m_Context = ed::CreateEditor(&config);
		ed::SetCurrentEditor(m_Context);
		ApplyNodeEditorStyle();
		ed::SetCurrentEditor(nullptr);

		// Order matters: a tool reads what the ones before it set this frame
		m_Tools.push_back(std::make_unique<LinkDragTool>(m_AddMenu));
		m_Tools.push_back(std::make_unique<BoxSelectTool>());
		m_Tools.push_back(std::make_unique<LinkStrokeTool>());
		m_Tools.push_back(std::make_unique<DropOnLinkTool>());
		m_Tools.push_back(std::make_unique<LazyConnectTool>());
		m_Tools.push_back(std::make_unique<GrabTool>());
	}

	NodeGraphEditor::~NodeGraphEditor() {
		if (m_Context) ed::DestroyEditor(m_Context);
	}

	// ============================================================================
	// FRAME
	// ============================================================================

	void NodeGraphEditor::ResetView(bool frame) {
		m_State.PositionsDirty = true;
		m_State.SocketPos.clear();
		if (frame) m_FrameDelay = 2;
		for (auto& tool : m_Tools) tool->Reset();
	}

	bool NodeGraphEditor::Draw(NodeGraph& root, const char* emptyHint) {
		bool changed = false;
		if (m_Groups.ApplyRequests(root)) {
			ed::SetCurrentEditor(m_Context);
			ed::ClearSelection();
			ed::SetCurrentEditor(nullptr);
		}
		NodeGraph& graph = m_Groups.Resolve(root);
		m_CurrentGraph = &graph;
		// Restored by undo: same graph, other nodes
		if (root.GetRevision() != m_LastRevision) {
			m_LastRevision = root.GetRevision();
			ResetView(false);
		}
		if (&graph != m_LastGraph) {
			m_LastGraph = &graph;
			ResetView(true);
		}

		ImGui::PushItemFlag(ImGuiItemFlags_NoTabStop, true);   // Tab opens / closes groups
		ed::SetCurrentEditor(m_Context);
		const ImVec2 corner = ImGui::GetCursorScreenPos(), space = ImGui::GetContentRegionAvail();
		const ImVec2 center = ed::ScreenToCanvas(ImVec2(corner.x + space.x * 0.5f, corner.y + space.y * 0.5f));
		m_ViewCenter = { center.x, center.y };
		ed::Begin(m_ID.c_str());
		m_State.Mouse = ImGui::GetMousePos();   // canvas space inside Begin / End
		m_State.Hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);

		DrawNodes(graph, changed);
		DrawLinks(graph);
		ReadSelection();

		HandleDeletion(graph, changed);
		HandleShortcuts(graph, changed);
		for (auto& tool : m_Tools) tool->Update(graph, m_State, changed);

		// Keep node positions in the data model (saved with the asset)
		for (auto& node : graph.GetNodes()) {
			ImVec2 p = ed::GetNodePosition(ed::NodeId(node.NodeID));
			if (p.x != FLT_MAX && (p.x != node.Position.x || p.y != node.Position.y)) node.Position = { p.x, p.y };
		}

		m_SelectedNode = 0;
		if (ed::GetSelectedObjectCount() > 0) {
			ed::NodeId selected[1];
			if (ed::GetSelectedNodes(selected, 1) > 0) m_SelectedNode = selected[0].Get();
		}

		if (m_FrameDelay > 0 && !graph.GetNodes().empty() && --m_FrameDelay == 0)
			ed::NavigateToContent(0.0f);

		DrawPopups(graph, changed);

		ed::End();
		ed::SetCurrentEditor(nullptr);
		ImGui::PopItemFlag();

		HandleCanvasDrop(graph, changed);
		DrawOverlays(root);

		if (graph.GetNodes().empty() && emptyHint) {
			ImVec2 min = ImGui::GetItemRectMin();
			ImGui::GetWindowDrawList()->AddText(ImVec2(min.x + 12, min.y + 12), ImGui::GetColorU32(ImGuiCol_TextDisabled), emptyHint);
		}
		if (changed) {
			graph.Touch();
			if (&graph != &root) {
				// Edits inside a group: refresh the group sockets and recompile the material
				root.SyncGroupsDeep();
				root.Touch();
			}
		}
		return changed;
	}

	void NodeGraphEditor::DrawNodes(NodeGraph& graph, bool& changed) {
		m_Renderer.BeginFrame(graph);
		// Index loop: the body callbacks never add nodes, but be safe with references
		for (size_t i = 0; i < graph.GetNodes().size(); i++) {
			Node& node = graph.GetNodes()[i];
			if (m_State.PositionsDirty) ed::SetNodePosition(ed::NodeId(node.NodeID), ImVec2(node.Position.x, node.Position.y));
			m_Renderer.Draw(graph, node, changed);
		}
		m_State.PositionsDirty = false;
		if (!m_AddedNodes.empty()) {
			ed::ClearSelection();
			for (ID id : m_AddedNodes) if (graph.FindNode(id)) ed::SelectNode(ed::NodeId(id), true);
			m_AddedNodes.clear();
		}
	}

	void NodeGraphEditor::DrawLinks(const NodeGraph& graph) {
		// Tinted by the source socket type
		for (const auto& link : graph.GetLinks()) {
			const Pin* from = graph.FindPin(link.FromPin);
			ImVec4 color = from ? PinTypeColor(from->Type) : ImVec4(1, 1, 1, 1);
			float width = from && from->Type == PinType::Flow ? 3.0f : 2.2f;
			// Execution that just went through it
			if (Config.GetLinkActivity) if (const float glow = Config.GetLinkActivity(link); glow > 0.0f) {
				color = ImVec4(color.x + (1.0f - color.x) * glow, color.y + (0.62f - color.y) * glow, color.z + (0.15f - color.z) * glow, 1.0f);
				width += 2.5f * glow;
			}
			ed::Link(ed::LinkId(link.LinkID), ed::PinId(link.FromPin), ed::PinId(link.ToPin), color, width);
		}
	}

	void NodeGraphEditor::ReadSelection() {
		std::vector<ed::NodeId> selected(static_cast<size_t>(std::max(ed::GetSelectedObjectCount(), 0)));
		const int count = selected.empty() ? 0 : ed::GetSelectedNodes(selected.data(), static_cast<int>(selected.size()));
		m_State.Selection.clear();
		for (int i = 0; i < count; i++) m_State.Selection.push_back(selected[i].Get());
	}

	void NodeGraphEditor::HandleDeletion(NodeGraph& graph, bool& changed) {
		if (!ed::BeginDelete()) return;
		ed::LinkId linkId;
		while (ed::QueryDeletedLink(&linkId)) {
			if (ed::AcceptDeletedItem() && graph.RemoveLink(linkId.Get())) changed = true;
		}
		ed::NodeId nodeId;
		while (ed::QueryDeletedNode(&nodeId)) {
			const Node* node = graph.FindNode(nodeId.Get());
			const NodeTypeInfo* info = node ? NodeWrangler::InfoOf(graph, *node) : nullptr;
			if (info && info->Unique) { ed::RejectDeletedItem(); continue; }
			if (ed::AcceptDeletedItem() && graph.RemoveNode(nodeId.Get())) changed = true;
		}
		ed::EndDelete();
	}

	// ============================================================================
	// KEYS
	// ============================================================================

	void NodeGraphEditor::HandleShortcuts(NodeGraph& graph, bool& changed) {
		// The keys are remappable actions (Input Settings > Node Editor); their scope is active
		// with the mouse over the canvas, or while its window has the focus
		const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
		if (m_State.Hovered || focused) Shortcuts::Activate(ShortcutScope::NodeEditor);
		if (Config.EnableGroups) m_Groups.HandleInput(graph, m_State.Selection);
		if (!m_State.Hovered) return;

		const std::vector<ID>& ids = m_State.Selection;
		using Shortcuts::Pressed;

		if (Pressed("NodeEditor.AddMenu")) m_AddMenu.Open(m_State.Mouse);
		// (Delete is handled by the node editor itself)
		if (Pressed("NodeEditor.Delete")) {
			for (ID id : ids) ed::DeleteNode(ed::NodeId(id));
		}
		if (Pressed("NodeEditor.Duplicate") && !ids.empty()) {
			ed::ClearSelection();
			for (ID id : ids) {
				if (Node* copy = graph.DuplicateNode(id, glm::vec2(30.0f, 30.0f))) {
					ed::SetNodePosition(ed::NodeId(copy->NodeID), ImVec2(copy->Position.x, copy->Position.y));
					ed::SelectNode(ed::NodeId(copy->NodeID), true);
					changed = true;
				}
			}
		}
		// Through the system clipboard, so it works between materials (and projects)
		if (Pressed("NodeEditor.Copy") && !ids.empty())
			ImGui::SetClipboardText(graph.ExportNodes(ids).c_str());
		if (Pressed("NodeEditor.Paste")) {
			if (const char* text = ImGui::GetClipboardText(); text && strstr(text, "Nodes:")) {
				const auto added = graph.ImportNodes(text, { m_State.Mouse.x, m_State.Mouse.y });
				if (!added.empty()) { SelectAdded(added); changed = true; }
			}
		}

		// ---- Node Wrangler ----
		const bool link = Pressed("NodeEditor.Link"), replace = Pressed("NodeEditor.LinkReplace");
		if ((link || replace) && ids.size() >= 2) {
			if (NodeWrangler::MakeLinks(graph, ids, replace)) changed = true;
		}
		if (Pressed("NodeEditor.Dissolve")) {
			for (ID id : ids) if (NodeWrangler::Dissolve(graph, id)) { ed::DeleteNode(ed::NodeId(id)); changed = true; }
		}
		if (Pressed("NodeEditor.SwapInputs")) {
			for (ID id : ids) if (NodeWrangler::SwapInputs(graph, id)) changed = true;
		}
		if (Pressed("NodeEditor.HideUnused")) {
			for (ID id : ids) if (NodeWrangler::ToggleHideUnused(graph, id)) changed = true;
		}
		// Texture setups (domain specific, e.g. materials)
		const bool texture = Pressed("NodeEditor.TextureSetup"), principled = Pressed("NodeEditor.PrincipledSetup");
		if ((texture || principled) && ids.size() == 1) {
			if (principled) { if (Config.OnPrincipledTextureSetup && Config.OnPrincipledTextureSetup(graph, ids[0])) changed = true; }
			else if (Config.OnTextureSetup && Config.OnTextureSetup(graph, ids[0])) changed = true;
			m_State.PositionsDirty = true;
		}
		// Node groups: make (and enter), ungroup
		if (Config.EnableGroups) {
			if (Pressed("NodeEditor.Group") && !ids.empty()) {
				if (const ID group = graph.MakeGroup(ids)) {
					changed = true;
					ed::ClearSelection();
					m_State.PositionsDirty = true;
					m_Groups.Push(group);
				}
			}
			if (Pressed("NodeEditor.Ungroup")) {
				for (ID id : ids) if (const Node* n = graph.FindNode(id); n && n->IsGroup() && graph.Ungroup(id)) changed = true;
				ed::ClearSelection();
				m_State.PositionsDirty = true;
			}
		}

		// Immediate navigation: the animated variant never advanced here
		if (Pressed("NodeEditor.FrameAll")) RequestFrameAll();   // same path as the Frame All button
		if (Pressed("NodeEditor.FrameSelected")) {
			if (!ids.empty()) ed::NavigateToSelection(false, 0.0f);
			else ed::NavigateToContent(0.0f);
		}

		const ImGuiIO& io = ImGui::GetIO();
		// Ctrl+Shift+Click: preview the node's output (cycles through outputs)
		if (io.KeyCtrl && io.KeyShift && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			const ed::NodeId hovered = ed::GetHoveredNode();
			if (hovered && Config.OnPreviewNode) {
				const ID nodeID = hovered.Get();
				m_PreviewOutput = (m_PreviewNode == nodeID) ? m_PreviewOutput + 1 : 0;
				m_PreviewNode = nodeID;
				if (Config.OnPreviewNode(graph, nodeID, m_PreviewOutput)) { changed = true; m_State.PositionsDirty = true; }
			}
		}
	}

	// ============================================================================
	// POPUPS, DROPS, OVERLAYS
	// ============================================================================

	void NodeGraphEditor::DrawPopups(NodeGraph& graph, bool& changed) {
		// Mouse position in canvas space must be read before suspending
		const ImVec2 canvasMouse = ImGui::GetMousePos();

		ed::Suspend();

		ed::NodeId contextNode = 0;
		ed::LinkId contextLink = 0;
		const bool suppress = m_State.SuppressContextMenu || ImGui::GetIO().KeyAlt || m_State.Stroking;
		m_State.SuppressContextMenu = false;
		if (suppress) {
			// A tool used the right button (Alt+RMB lazy connect, strokes, grab cancel): swallow the menus
			ed::NodeId n; ed::LinkId l;
			ed::ShowNodeContextMenu(&n); ed::ShowLinkContextMenu(&l); ed::ShowBackgroundContextMenu();
		}
		else if (ed::ShowNodeContextMenu(&contextNode)) {
			ImGui::OpenPopup("##NodeContext");
			m_ContextNode = contextNode.Get();
		}
		else if (ed::ShowLinkContextMenu(&contextLink)) {
			ImGui::OpenPopup("##LinkContext");
			m_ContextLink = contextLink.Get();
		}
		else if (ed::ShowBackgroundContextMenu()) {
			m_AddMenu.Open(canvasMouse);
		}

		if (m_AddMenu.Draw(graph, Config, m_State.Mouse)) changed = true;

		if (ContextMenu::Begin("##NodeContext")) {
			if (ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
			const ID nodeID = m_ContextNode;
			if (ContextMenu::Item("Duplicate", Icon::Duplicate, "Shift+D")) {
				if (Node* copy = graph.DuplicateNode(nodeID, glm::vec2(30.0f, 30.0f))) {
					ed::SetNodePosition(ed::NodeId(copy->NodeID), ImVec2(copy->Position.x, copy->Position.y));
					changed = true;
				}
			}
			if (ContextMenu::Item("Copy", Icon::File, "Ctrl+C")) ImGui::SetClipboardText(graph.ExportNodes({ nodeID }).c_str());
			if (Config.DrawNodeMenuExtra && Config.DrawNodeMenuExtra(graph, nodeID)) changed = true;
			ImGui::Separator();
			if (ContextMenu::DangerItem("Delete", Icon::Trash, "X")) ed::DeleteNode(ed::NodeId(nodeID));
			ContextMenu::End();
		}
		if (ContextMenu::Begin("##LinkContext")) {
			if (ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
			const ID linkID = m_ContextLink;
			if (ContextMenu::DangerItem("Delete Link", Icon::Trash)) { if (graph.RemoveLink(linkID)) changed = true; }
			ContextMenu::End();
		}

		// Generic popup (drop-downs, color pickers, ramp stops...)
		if (m_State.OpenPopup) {
			ImGui::OpenPopup("##NodeEdPopup");
			m_State.OpenPopup = false;
		}
		if (ImGui::BeginPopup("##NodeEdPopup")) {
			if (ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
			if (m_State.PopupContent && m_State.PopupContent(graph)) changed = true;
			ImGui::EndPopup();
		}
		else {
			m_State.PopupContent = nullptr;
		}

		ed::Resume();
	}

	void NodeGraphEditor::HandleCanvasDrop(NodeGraph& graph, bool& changed) {
		// Drop on the canvas (an image from the Content Browser becomes an Image Texture node).
		// Smaller targets (the image slot of a node) win over this one.
		if (!Config.OnCanvasDrop) return;
		const ImRect canvas(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
		if (!ImGui::BeginDragDropTargetCustom(canvas, ImGui::GetID("##canvasdrop"))) return;
		for (const std::string& type : Config.CanvasDropPayloads) if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(type.c_str())) {
			if (Config.OnCanvasDrop(graph, *payload, glm::vec2(m_State.Mouse.x, m_State.Mouse.y))) {
				changed = true;
				m_State.PositionsDirty = true;
			}
		}
		ImGui::EndDragDropTarget();
	}

	void NodeGraphEditor::DrawOverlays(NodeGraph& root) {
		// Above the nodes, in screen space
		ImDrawList* dl = ImGui::GetWindowDrawList();
		for (const auto& tool : m_Tools) tool->DrawOverlay(*dl);
		m_Renderer.DrawColorDragPreview(*dl);
		m_Groups.DrawBreadcrumb(*dl, ImGui::GetItemRectMin(), root, Config.RootName, Config.OnSaveGroup);
	}

} // namespace Lunex::UI
