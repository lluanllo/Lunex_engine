#pragma once

/**
 * @file NodeGraphConfig.h
 * @brief What the panel that owns a node canvas gives it: settings and the hooks of its
 * domain (material previews, blueprint activity, texture setups...). The canvas itself
 * knows nothing about materials or blueprints.
 */

#include "Graph/NodeGraph.h"

#include <imgui.h>
#include <glm/glm.hpp>

#include <functional>
#include <string>
#include <vector>

namespace Lunex::UI {

	struct NodeGraphConfig {
		// ---- Settings ----
		// Node groups (Ctrl+G make, Tab or double-click enter / Tab exit, Ctrl+Alt+G ungroup)
		bool EnableGroups = false;
		std::string RootName = "Material";             // first step of the group breadcrumb
		// Which node types the Add menu offers in a graph (e.g. states only inside a state machine); null = all
		std::function<bool(const Graph::NodeGraph&, const Graph::NodeTypeInfo&)> FilterNodeType;
		// Payloads OnCanvasDrop accepts
		std::vector<std::string> CanvasDropPayloads = { "CONTENT_BROWSER_ITEM" };

		// ---- Node drawing ----
		// Custom node body, drawn between the drop-downs and the inputs. Return true if changed.
		std::function<bool(Graph::Node&)> DrawNodeBody;
		// Value of an unlinked input drawn by the document (asset fields...): false = the standard widget.
		// `changed` is set when the value changed
		std::function<bool(Graph::Node&, Graph::Pin&, float width, bool& changed)> DrawInputValue;
		// Optional preview image drawn above a node (Blender node previews): return false for none
		std::function<bool(Graph::Node&, ImTextureID& texture, ImVec2& uv0, ImVec2& uv1)> GetNodePreview;
		// Live state (running blueprints): 0..1 glow of a node / link, text floating above a node
		std::function<float(const Graph::Node&)> GetNodeActivity;
		std::function<float(const Graph::Link&)> GetLinkActivity;
		std::function<bool(const Graph::Node&, std::string& text)> GetNodeBadge;

		// ---- Editing ----
		// Something dropped on the empty canvas (e.g. an image from the Content Browser), at `position`
		// in canvas space. Return true when nodes were added.
		std::function<bool(Graph::NodeGraph&, const ImGuiPayload& payload, const glm::vec2& position)> OnCanvasDrop;
		// Extra entries of the Add menu (e.g. the group library) / of the node context menu.
		// Return true when the graph changed.
		std::function<bool(Graph::NodeGraph&, const glm::vec2& spawn)> DrawAddMenuExtra;
		std::function<bool(Graph::NodeGraph&, Graph::ID node)> DrawNodeMenuExtra;
		// Save button in the header of a group node / of the breadcrumb
		std::function<void(Graph::NodeGraph&, Graph::ID node)> OnSaveGroup;

		// ---- Node Wrangler (domain specific; return true when the graph changed) ----
		std::function<bool(Graph::NodeGraph&, Graph::ID node, int outputIndex)> OnPreviewNode;   // Ctrl+Shift+Click
		std::function<bool(Graph::NodeGraph&, Graph::ID node)> OnTextureSetup;                   // Ctrl+T
		std::function<bool(Graph::NodeGraph&, Graph::ID node)> OnPrincipledTextureSetup;         // Ctrl+Shift+T
	};

}
