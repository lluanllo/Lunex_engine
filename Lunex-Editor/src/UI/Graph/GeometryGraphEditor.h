#pragma once

/**
 * @file GeometryGraphEditor.h
 * @brief The editing of geometry node graphs, on top of the GraphWorkspace every node editor
 * shares (same canvas, groups, library and details as the shading graphs):
 *
 *  - the root graph's interface: the parameters each entity sets in its Geometry Nodes component
 *  - asset fields: materials (.lumat dropped or picked), images, the entity of Object Info
 *  - drops on the canvas: a material makes a Set Material, an image an Image Texture
 *  - the errors of the last evaluation above their nodes
 *
 * The panel around it adds the document (the .lugeo, saving, the entity it is looked at on).
 */

#include "UI/Graph/GraphWorkspace.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Lunex::UI {

	class GeometryGraphEditor {
	public:
		struct Config {
			std::function<std::shared_ptr<Graph::NodeGraph>()> Root;   // graph being edited (null = none)
			std::function<void()> OnChanged;                            // an edit was committed to the graph
			std::function<std::vector<std::string>()> EntityNames;       // choices of Object Info
			std::function<bool(const Graph::Node&, std::string& text)> NodeMessage;   // error of a node
		};

		explicit GeometryGraphEditor(Config config);
		~GeometryGraphEditor();

		bool DrawWorkspace(Graph::NodeGraph& graph, const char* emptyHint, float& sidebarRatio, const std::function<void()>& sidebarExtra = {}) {
			return m_Workspace->Draw(graph, emptyHint, sidebarRatio, sidebarExtra);
		}
		NodeGraphEditor& Editor() { return m_Workspace->Editor(); }
		NodeGroupLibrary& Library() { return m_Workspace->Library(); }
		void SetProjectAssets(const std::filesystem::path& assets) { m_Workspace->SetProjectAssets(assets); }

	private:
		// Material / image / entity fields; false = not an asset field (the standard widget)
		bool AssetField(Graph::Node& node, Graph::Pin& pin, float width, bool& changed);
		bool MaterialField(Graph::Pin& pin, float width);
		bool ImageField(Graph::Pin& pin, float width);
		bool NatureField(Graph::Pin& pin, float width);
		bool EntityField(Graph::Pin& pin, float width);
		bool CanvasDrop(Graph::NodeGraph& graph, const ImGuiPayload& payload, const glm::vec2& at);

		Config m_Config;
		std::unique_ptr<GraphWorkspace> m_Workspace;
	};

}
