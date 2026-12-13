#pragma once

/**
 * @file NodeGroupLibrary.h
 * @brief Saved node groups (.lunodegroup) for any node editor: materials and blueprints.
 *
 *  - Save button in the header of a group node, in its context menu and in the group breadcrumb
 *  - Project library (Assets/<folder>) and global library (every project)
 *  - Add menu entries, drag & drop from the Content Browser, "Append" from another asset
 */

#include "NodeGraphEditor.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Lunex::UI {

	class NodeGroupLibrary {
	public:
		struct Config {
			std::string Folder = "NodeGroups";       // under the project assets / the user data folder
			std::string AssetName = "material";      // "Group (this material)"
			std::string OutputType;                  // node left out of "All the nodes" when appending
			const char* FileFilter = nullptr;        // append dialog
		};

		// Hooks itself into the editor. `root` returns the graph being edited (null = none).
		NodeGroupLibrary(NodeGraphEditor& editor, Config config, std::function<std::shared_ptr<Graph::NodeGraph>()> root, std::function<void()> onChanged);

		void SetProjectAssets(const std::filesystem::path& assets) { m_ProjectAssets = assets; }
		void RequestAppend() { m_OpenAppend = true; }
		// Name + destination dialog
		void RequestSave(Graph::NodeGraph& graph, Graph::ID node);
		bool AppendFile(Graph::NodeGraph& graph, const std::filesystem::path& file, const glm::vec2& at);
		// Once per frame, in the window that owns the canvas
		void DrawPopups();

	private:
		struct Entry { std::string Name; std::filesystem::path File; };
		struct AppendItem { std::string Name; std::string Text; bool Selected = true; };

		std::filesystem::path ProjectFolder() const;
		std::filesystem::path GlobalFolder() const;
		static std::vector<Entry> List(const std::filesystem::path& folder);
		bool DrawAddMenu(Graph::NodeGraph& graph, const glm::vec2& at);
		void DrawSavePopup();
		void DrawAppendPopup();

		NodeGraphEditor& m_Editor;
		Config m_Config;
		std::function<std::shared_ptr<Graph::NodeGraph>()> m_Root;
		std::function<void()> m_OnChanged;
		std::filesystem::path m_ProjectAssets;

		bool m_OpenAppend = false;
		std::vector<AppendItem> m_AppendItems;
		std::string m_AppendSource;

		bool m_OpenSave = false;
		std::string m_SaveText;        // exported group
		char m_SaveName[64] = {};
		int m_SaveTarget = 0;          // 0 project, 1 global
		std::string m_SaveStatus;
	};

}
