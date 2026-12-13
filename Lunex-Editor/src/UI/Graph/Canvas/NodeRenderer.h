#pragma once

/**
 * @file NodeRenderer.h
 * @brief Draws the nodes of a canvas the Blender way.
 *
 * Header coloured by category (open / save buttons on groups), outputs on top, then the
 * drop-downs, numeric properties and toggles of the type, the custom body of the owning
 * panel, and the inputs with their inline values (sliders, colour swatches, vectors,
 * strings), grouped in collapsible panels. The side edges resize the node. Activity glow,
 * badges and previews float around it.
 */

#include "CanvasState.h"
#include "UI/Graph/NodeGraphConfig.h"

#include <glm/glm.hpp>

#include <string>
#include <unordered_set>

namespace Lunex::UI {

	class GroupNavigator;

	class NodeRenderer {
	public:
		NodeRenderer(CanvasState& state, const NodeGraphConfig& config, GroupNavigator& groups)
			: m_State(state), m_Config(config), m_Groups(groups) {}

		// Once per frame, before the nodes
		void BeginFrame(const Graph::NodeGraph& graph);
		void Draw(Graph::NodeGraph& graph, Graph::Node& node, bool& changed);

		// Colour swatch: click opens a picker, drag onto another swatch copies the colour.
		// pinID 0 edits the node value
		bool ColorField(Graph::ID nodeID, Graph::ID pinID, glm::vec4& color, float width, float height = 0.0f);
		// Swatch following the mouse while a colour is dragged (above the nodes, after ed::End)
		void DrawColorDragPreview(ImDrawList& drawList);

	private:
		struct Layout {
			const Graph::NodeTypeInfo* Info = nullptr;
			ImVec2 Origin{ 0, 0 };
			float Width = 0.0f;              // whole node
			float Inner = 0.0f;              // inside the margins
			float RowHeight = 0.0f;
			float HeaderBottom = 0.0f;
			bool HideUnused = false;         // Ctrl+H
		};

		bool IsLinked(Graph::ID pin) const { return m_Linked.count(pin) > 0; }
		float NodeWidth(const Graph::Node& node, const Graph::NodeTypeInfo* info) const;

		void DrawHeader(Graph::NodeGraph& graph, Graph::Node& node, Layout& layout);
		void DrawGroupButtons(Graph::NodeGraph& graph, Graph::Node& node, const Layout& layout);
		void DrawOutputs(Graph::Node& node, const Layout& layout);
		void DrawProperties(Graph::Node& node, const Layout& layout, bool& changed);
		void DrawEnum(Graph::Node& node, const std::string& key, const std::vector<std::string>& options, const Layout& layout);
		void DrawCustomBody(Graph::Node& node, const Layout& layout, bool& changed);
		void DrawInputs(Graph::Node& node, const Layout& layout, bool& changed);
		bool DrawPanelHeader(Graph::Node& node, const std::string& panel, const Layout& layout, bool& open);
		void DrawResizeEdges(Graph::Node& node, const Layout& layout, bool& changed);
		void DrawDecorations(Graph::Node& node, const Layout& layout);
		void DrawReroute(Graph::Node& node);

		void SocketRow(Graph::Pin& pin, bool output, float y, const Layout& layout);
		void DrawSocket(const Graph::Pin& pin, bool connected, const ImVec2& center);
		bool DrawInputValue(Graph::Node& node, Graph::Pin& pin, float width);

		CanvasState& m_State;
		const NodeGraphConfig& m_Config;
		GroupNavigator& m_Groups;

		std::unordered_set<Graph::ID> m_Linked;   // pins with a link, this frame
		float m_ResizeGrab = 0.0f;                // mouse to edge when a resize started
		bool m_DraggingColor = false;
		glm::vec4 m_DragColor{ 1.0f };
	};

}
