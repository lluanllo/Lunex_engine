#pragma once

/**
 * @file NodeGraphEditor.h
 * @brief Blender-style canvas for any Graph::NodeGraph (imgui-node-editor).
 *
 * Shared by the material node editor and the blueprint (visual scripting) editor. The owning
 * panel fills `Config` (settings and domain hooks); the canvas puts the pieces together:
 *
 *  - Canvas/NodeRenderer      the nodes: headers, sockets, inline values, panels, resizing
 *  - Canvas/Tools/            mouse tools, one class each (CanvasTool): link drag, box select,
 *                             knife / reroute strokes, drop on link, lazy connect, grab (G)
 *  - Canvas/AddNodeMenu       Shift+A / right click / link released on empty space
 *  - Canvas/GroupNavigator    entered groups, Tab, breadcrumb
 *  - Operations/NodeWrangler  graph edits without UI (make links, dissolve, swap, insert...)
 *
 * Keys handled here: X / Delete delete, Shift+D duplicate, Ctrl+C / Ctrl+V copy through the
 * clipboard, F / Shift+F make links, Ctrl+X dissolve, Alt+S swap inputs, Ctrl+H hide unused
 * sockets, Ctrl+T / Ctrl+Shift+T texture setups, Ctrl+G group, Ctrl+Alt+G ungroup, Home frame
 * all, Period frame selected, Ctrl+Shift+Click preview output.
 */

#include "NodeGraphConfig.h"
#include "NodeGraphStyle.h"
#include "Canvas/AddNodeMenu.h"
#include "Canvas/CanvasState.h"
#include "Canvas/CanvasTool.h"
#include "Canvas/GroupNavigator.h"
#include "Canvas/NodeRenderer.h"

#include <imgui.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ax::NodeEditor { struct EditorContext; }

namespace Lunex::UI {

	class NodeGraphEditor {
	public:
		explicit NodeGraphEditor(const std::string& id);
		~NodeGraphEditor();

		NodeGraphEditor(const NodeGraphEditor&) = delete;
		NodeGraphEditor& operator=(const NodeGraphEditor&) = delete;

		// Settings and hooks of the owning panel
		NodeGraphConfig Config;

		// Draws the canvas filling the current content region. Returns true when the graph changed.
		// `graph` is the root graph: when a group is being edited, its subgraph is drawn instead.
		bool Draw(Graph::NodeGraph& graph, const char* emptyHint = nullptr);

		void RequestFrameAll() { m_FrameDelay = 2; }

		// Selection (first selected node, 0 = none) - the node lives in GetCurrentGraph()
		Graph::ID GetSelectedNode() const { return m_SelectedNode; }
		// The middle of what the canvas shows, where nodes added from outside go
		glm::vec2 ViewCenter() const { return m_ViewCenter; }
		// Nodes added from outside the canvas: placed and selected on the next frame
		void SelectAdded(const std::vector<Graph::ID>& nodes) { m_AddedNodes = nodes; m_State.PositionsDirty = true; }

		// Node groups
		void EnterGroup(Graph::ID node) { m_Groups.RequestEnter(node); }
		void ExitGroup() { m_Groups.RequestExit(1); }
		void ExitAllGroups() { m_Groups.ExitAll(); }
		bool IsInsideGroup() const { return m_Groups.IsInside(); }
		// The node whose graph is shown (a group, a state machine, a state...), 0 = the root
		Graph::ID GetCurrentOwner() const { return m_Groups.Current(); }
		Graph::NodeGraph* GetCurrentGraph() const { return m_CurrentGraph; }
		// The graph being edited (root, or the subgraph of the entered group)
		Graph::NodeGraph& ResolveCurrentGraph(Graph::NodeGraph& root) { return m_Groups.Resolve(root); }

		// Opens a popup at the mouse (popups can't be opened from inside the canvas directly)
		void RequestPopup(std::function<bool(Graph::NodeGraph&)> content) { m_State.RequestPopup(std::move(content)); }
		// Colour swatch for DrawNodeBody callbacks (picker popup, drag to copy). pinID 0 = node value
		bool ColorField(Graph::ID nodeID, Graph::ID pinID, glm::vec4& color, float width, float height = 0.0f) {
			return m_Renderer.ColorField(nodeID, pinID, color, width, height);
		}

	private:
		void ResetView(bool frame);
		void DrawNodes(Graph::NodeGraph& graph, bool& changed);
		void DrawLinks(const Graph::NodeGraph& graph);
		void ReadSelection();
		void HandleDeletion(Graph::NodeGraph& graph, bool& changed);
		void HandleShortcuts(Graph::NodeGraph& graph, bool& changed);
		void DrawPopups(Graph::NodeGraph& graph, bool& changed);
		void HandleCanvasDrop(Graph::NodeGraph& graph, bool& changed);
		void DrawOverlays(Graph::NodeGraph& root);

		ax::NodeEditor::EditorContext* m_Context = nullptr;
		std::string m_ID;
		Graph::NodeGraph* m_LastGraph = nullptr;
		Graph::NodeGraph* m_CurrentGraph = nullptr;
		uint64_t m_LastRevision = 0;
		int m_FrameDelay = 2;
		glm::vec2 m_ViewCenter{ 0.0f };
		Graph::ID m_SelectedNode = 0;
		std::vector<Graph::ID> m_AddedNodes;

		// Context menus and the Ctrl+Shift+Click preview cycle
		Graph::ID m_ContextNode = 0, m_ContextLink = 0;
		Graph::ID m_PreviewNode = 0;
		int m_PreviewOutput = 0;

		CanvasState m_State;
		GroupNavigator m_Groups;
		AddNodeMenu m_AddMenu;
		NodeRenderer m_Renderer;
		std::vector<std::unique_ptr<CanvasTool>> m_Tools;   // updated and drawn in this order
	};

} // namespace Lunex::UI
