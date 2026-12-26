#pragma once

#include "Core/Core.h"
#include "Renderer/Texture.h"
#include "Project/ProjectVersioning.h"
#include "Editor/Project/ProjectTemplates.h"
#include "../UI/VersionControl/CloneView.h"
#include "../UI/VersionControl/VersionControlView.h"

#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <string>
#include <vector>

namespace Lunex {

	/**
	 * @class ProjectLauncherPanel
	 * @brief Startup project browser (Unreal-style).
	 *
	 * Sections: Projects (recent grid with auto-captured thumbnails and what git says of each), New
	 * Project (templates), Clone from Git, Version Control (git history of the selected project as a tree in
	 * space) and the older local snapshots.
	 *
	 * Shown full-window when the editor starts without a project. Recent projects are
	 * stored per user in %APPDATA%/Lunex/RecentProjects.txt (one path per line,
	 * most recent first).
	 */
	class ProjectLauncherPanel {
	public:
		struct RecentProject {
			std::filesystem::path ProjectFile;
			std::string Name;
			std::string LastOpened;   // formatted local time
			bool Exists = true;
			GitSummary Git;           // read in the background
		};

		ProjectLauncherPanel();

		enum class Section { Projects, Create, Clone, Git, Versions };

		void Open() { m_IsOpen = true; m_Section = Section::Projects; RefreshRecentInfo(); m_Thumbnails.clear(); }
		void OpenCreate() { Open(); m_Section = Section::Create; }
		// From the editor: version control of the open project
		void OpenVersionControl(const std::filesystem::path& projectFile, const std::string& unsavedHint);
		void Close() { m_IsOpen = false; }
		bool IsOpen() const { return m_IsOpen; }

		void OnImGuiRender();

		// Call whenever a project is opened/created so it shows up first next time
		void AddRecentProject(const std::filesystem::path& projectFile);

		std::vector<std::filesystem::path> GetRecentProjects() const;   // the last opened first

		void SetOnOpenProject(std::function<void(const std::filesystem::path&)> cb) { m_OnOpenProject = std::move(cb); }
		void SetOnBrowseProject(std::function<void()> cb) { m_OnBrowseProject = std::move(cb); }
		void SetOnCreateProject(std::function<void(const std::string&, const std::filesystem::path&, ProjectTemplate)> cb) { m_OnCreateProject = std::move(cb); }

	private:
		static std::filesystem::path GetRecentFilePath();
		void LoadRecent();
		void SaveRecent() const;
		void RefreshRecentInfo();
		void RemoveRecent(size_t index);

		void DrawSidebar(float width, float height);
		void DrawProjectsSection(int& openRequest, int& removeRequest);
		void DrawCreateSection();
		void DrawCloneSection();
		void DrawTemplates(float width);
		void DrawCard(int index, ImVec2 size, int& openRequest, int& removeRequest);
		void ReadGitStates();
		void TakeGitStates();
		void DrawVersionsSection();
		void DrawGitSection();
		void SelectGitProject();
		Ref<Texture2D> GetThumbnail(const std::filesystem::path& projectFile);
		void RefreshVersions();

	private:
		bool m_IsOpen = false;
		bool m_CommandLineChecked = false;   // "Lunex-Editor.exe <project.lunex>" skips the launcher
		std::vector<RecentProject> m_Recent;
		int m_Selected = -1;
		char m_Filter[128] = "";
		Section m_Section = Section::Projects;

		// New project form
		char m_NewName[64] = "NewProject";
		char m_NewLocation[512] = "";
		std::string m_CreateError;
		ProjectTemplate m_Template = ProjectTemplate::DayAndNight;

		// Version control
		UI::VersionControlView m_Git;
		UI::CloneView m_Clone;
		std::future<std::map<std::string, GitSummary>> m_GitStates;   // by project file
		std::filesystem::path m_EditorProject;      // project open in the editor behind the launcher
		std::string m_UnsavedHint;
		bool m_ReloadEditor = false;                // its files changed: open it again when leaving

		// Versions
		char m_SnapshotMessage[256] = "";
		std::vector<ProjectVersion> m_Versions;
		std::filesystem::path m_VersionsProject;
		std::string m_VersionStatus;

		struct ThumbnailEntry { Ref<Texture2D> Texture; std::filesystem::file_time_type Time; bool Missing = false; };
		std::map<std::string, ThumbnailEntry> m_Thumbnails;

		std::function<void(const std::filesystem::path&)> m_OnOpenProject;
		std::function<void()> m_OnBrowseProject;
		std::function<void(const std::string&, const std::filesystem::path&, ProjectTemplate)> m_OnCreateProject;

		static constexpr size_t MaxRecent = 20;
	};

} // namespace Lunex
