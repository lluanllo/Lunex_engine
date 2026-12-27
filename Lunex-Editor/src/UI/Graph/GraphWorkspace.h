#pragma once

/**
 * @file GraphWorkspace.h
 * @brief What every node editor of a document shares (shading, World, geometry nodes): the canvas,
 * the saved group library, the details sidebar (the selected node's options, values and sockets,
 * the group interface) and the shortcut hints. The editors of each kind of graph add their node
 * bodies, previews and drops through the hooks; the panels around them add their document.
 */

#include "UI/Graph/NodeGraphEditor.h"
#include "UI/Graph/NodeGroupLibrary.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Lunex::UI {

	class GraphWorkspace {
	public:
		struct Config {
			std::string EditorID;                         // ImGui id of the canvas
			std::string RootName;                         // breadcrumb root ("Material", "World", "Geometry")
			std::string DocumentName = "material";        // "Group (this material)", details text
			std::string OutputType;                       // node left out when appending "All the nodes"
			const char* LibraryFilter = nullptr;          // append dialog
			std::string Tip;                              // shown in the details when no node is selected
			std::string Hints;                            // status bar below the canvas
			// Socket types of a group interface
			std::vector<std::pair<const char*, Graph::PinType>> InterfaceTypes;
			bool ExtraFirst = false;                      // `sidebarExtra` above the details
			bool RootInterface = false;                   // the root graph has an interface too (its parameters)
			std::function<std::shared_ptr<Graph::NodeGraph>()> Root;   // graph being edited (null = none)
			std::function<void()> OnChanged;              // an edit was committed to the graph
			// Widgets of the document's own nodes in the details (constants, code...); true when changed
			std::function<bool(Graph::Node&, float width)> DrawNodeDetails;
			// Value of an unlinked input in the details; false = not handled (the standard widget is used)
			std::function<bool(Graph::Node&, Graph::Pin&, float width, bool& changed)> DrawPinValue;
		};

		explicit GraphWorkspace(Config config);
		~GraphWorkspace();

		// Details on the left (and `sidebarExtra`), the canvas on the right, the shortcut hints below;
		// true when the graph changed in the canvas
		bool Draw(Graph::NodeGraph& graph, const char* emptyHint, float& sidebarRatio, const std::function<void()>& sidebarExtra = {});
		// The selected node (or the group interface) of the graph shown in the canvas
		void DrawDetails();

		NodeGraphEditor& Editor() { return *m_Editor; }
		NodeGroupLibrary& Library() { return *m_Library; }
		std::shared_ptr<Graph::NodeGraph> Root() const { return m_Config.Root ? m_Config.Root() : nullptr; }
		void SetProjectAssets(const std::filesystem::path& assets) { m_Library->SetProjectAssets(assets); }
		void Changed() { if (m_Config.OnChanged) m_Config.OnChanged(); }

	private:
		bool DrawInterface(Graph::NodeGraph& graph);
		bool DrawPinValue(Graph::Node& node, Graph::Pin& pin, float width);

		Config m_Config;
		std::unique_ptr<NodeGraphEditor> m_Editor;
		std::unique_ptr<NodeGroupLibrary> m_Library;
	};

}
