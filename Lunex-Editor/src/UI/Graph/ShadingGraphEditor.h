#pragma once

/**
 * @file ShadingGraphEditor.h
 * @brief The editing every shading graph shares (materials and the World), on top of the
 * GraphWorkspace every node editor shares:
 *
 *  - node bodies: image thumbnails, color ramps, curves, Normal direction, Value / RGB, the World's HDRI
 *  - per-node previews (toggle), the Viewer (Ctrl+Shift+Click), Node Wrangler texture setups (Ctrl+T,
 *    Ctrl+Shift+T), images dropped on the canvas
 *  - details of the shading constants (Value, RGB) and the Custom Code node
 *
 * The panels around it only add their document: saving a material and its compile status, the sky
 * of the World.
 */

#include "Core/Core.h"
#include "Assets/Materials/MaterialGraphPreview.h"
#include "UI/Graph/GraphWorkspace.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

namespace Lunex {
	class Texture2D;
}

namespace Lunex::UI {

	class ShadingGraphEditor {
	public:
		struct Config {
			std::string EditorID;                         // ImGui id of the canvas
			std::string RootName;                         // breadcrumb root ("Material", "World")
			std::string OutputType;                       // the output node the Viewer feeds (its Surface)
			std::string DocumentName = "material";        // "Group (this material)", details text
			std::string Tip;                              // shown in the details when no node is selected
			std::function<std::shared_ptr<Graph::NodeGraph>()> Root;   // graph being edited (null = none)
			std::function<void()> OnChanged;              // an edit was committed to the graph
		};

		explicit ShadingGraphEditor(Config config);
		~ShadingGraphEditor();

		// Details on the left (then `sidebarExtra`), the canvas on the right, the shortcut hints below;
		// true when the graph changed in the canvas
		bool DrawWorkspace(Graph::NodeGraph& graph, const char* emptyHint, float& sidebarRatio, const std::function<void()>& sidebarExtra = {}) {
			return m_Workspace->Draw(graph, emptyHint, sidebarRatio, sidebarExtra);
		}
		// Re-renders the node previews when they are on and the graph changed (outside ImGui)
		void UpdatePreviews();
		void InvalidatePreviews() { m_Previews->Invalidate(); }
		// Toolbar toggle; true when it changed
		bool DrawPreviewToggle();

		NodeGraphEditor& Editor() { return m_Workspace->Editor(); }
		NodeGroupLibrary& Library() { return m_Workspace->Library(); }
		void SetProjectAssets(const std::filesystem::path& assets) { m_Workspace->SetProjectAssets(assets); }

	private:
		void Changed() { m_Workspace->Changed(); }
		bool CanvasDrop(Graph::NodeGraph& graph, const ImGuiPayload& payload, const glm::vec2& at);
		bool NodePreview(Graph::Node& node, ImTextureID& texture, ImVec2& uv0, ImVec2& uv1);

		// Node bodies and details
		bool DrawNodeBody(Graph::Node& node);
		bool DrawNodeDetails(Graph::Node& node, float width);
		bool DrawImageBody(Graph::Node& node);
		bool DrawShaderFileBody(Graph::Node& node);
		bool DrawNormalBody(Graph::Node& node);
		bool DrawEnvironmentBody(Graph::Node& node);
		Ref<Texture2D> GetThumbnail(const std::string& path);

		// Node Wrangler
		bool PreviewNode(Graph::NodeGraph& graph, Graph::ID node, int outputIndex);
		bool TextureSetup(Graph::NodeGraph& graph, Graph::ID node);
		bool PrincipledTextureSetup(Graph::NodeGraph& graph, Graph::ID node);

		Config m_Config;
		std::unique_ptr<GraphWorkspace> m_Workspace;
		std::unique_ptr<MaterialGraph::NodePreviewRenderer> m_Previews;
		bool m_ShowPreviews = false;   // the viewport shows the result; per-node previews on demand
		std::unordered_map<std::string, Ref<Texture2D>> m_Thumbnails;
	};

}
