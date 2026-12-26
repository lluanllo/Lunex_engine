#pragma once

/**
 * @file SceneDialog.h
 * @brief The editor's own Save Scene As / Open Scene dialogs over the project's assets (without
 * a project: the system's). The system's are still one button away.
 */

#include "Panels/ContentBrowser/DirectoryListing.h"
#include "UI/Components/DirectoryTree.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Lunex {

	class SceneDialog {
	public:
		using Chosen = std::function<void(const std::filesystem::path&)>;

		// One of `chosen` or `cancelled` is called. `current`: the file of the edited scene (empty: none)
		void OpenToSave(const std::filesystem::path& current, Chosen chosen, std::function<void()> cancelled);
		void OpenToOpen(const std::filesystem::path& current, Chosen chosen);
		// Inside the ImGui frame
		void OnImGuiRender();
		bool IsOpen() const { return m_Mode != Mode::Closed; }

	private:
		enum class Mode { Closed, Save, Open };

		struct SceneFile {
			std::filesystem::path Path;
			std::string Name;     // without extension
			std::string Folder;   // from the project: "Assets/Scenes"
			std::filesystem::file_time_type Time{};
			uintmax_t Size = 0;
			bool IsCurrent = false, IsStart = false;
		};

		bool Start(Mode mode, const std::filesystem::path& current);
		// The scenes of m_Folder (Save) or of all the assets (Open)
		void Scan();
		void DrawSave();
		void DrawOpen();
		void DrawFolders(float height);
		// A row whose label is the scene's name; true when clicked
		bool DrawRow(const SceneFile& file, bool selected, bool twoLines) const;
		// Empty path: cancelled
		void Finish(const std::filesystem::path& path);

		Mode m_Mode = Mode::Closed;
		Chosen m_Chosen;
		std::function<void()> m_Cancelled;

		std::filesystem::path m_Project, m_Assets, m_Current;
		std::filesystem::path m_Folder, m_ScannedFolder;   // Save
		double m_ScanTime = 0.0;
		std::vector<SceneFile> m_Files;
		std::filesystem::path m_Selected;                  // Open
		std::filesystem::path m_Accepted;                  // what this frame chose
		bool m_Cancel = false;

		DirectoryListing m_Listing;
		UI::DirectoryTree m_Tree;
		char m_Name[256] = {};
		char m_Search[128] = {};
		char m_FolderName[128] = {};
		std::string m_FolderError;
		bool m_NamingFolder = false, m_FocusFolder = false;
	};

}
