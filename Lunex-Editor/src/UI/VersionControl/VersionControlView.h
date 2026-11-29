#pragma once

/**
 * @file VersionControlView.h
 * @brief Git history of a project as a tree that grows from a planet into space: one picture (the
 *        project cover of that commit) per commit, its message below, branches as boughs.
 */

#include "Project/GitRepository.h"
#include "Renderer/Texture.h"

#include <imgui.h>

#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Lunex::UI {

	class VersionControlView {
	public:
		~VersionControlView();

		void SetProject(const std::filesystem::path& directory, const std::string& name);
		void Refresh();
		// Fills the current content region
		void Draw();

		// Files of the project changed on disk (branch change, restore, merge...)
		std::function<void()> OnFilesChanged;
		// Unsaved work in the editor: told before committing
		std::string UnsavedHint;

	private:
		struct Placed { int Lane = 0; ImVec2 Pos{ 0, 0 }; };
		struct Cover { enum class State { None, Loading, Ready, Missing } Status = State::None; std::filesystem::path File; Ref<Texture2D> Texture; };
		struct LoadedCover { std::filesystem::path File; Texture2D::DecodedImage Image; };
		struct Task { std::string Label; std::future<GitResult> Future; bool ChangesFiles = false; std::function<void(const GitResult&)> Then; };

		void Poll();
		void Run(const std::string& label, bool changesFiles, std::function<GitResult(GitRepository&)> work, std::function<void(const GitResult&)> then = {});
		void Layout();
		void DrawSpace(ImDrawList* dl, const ImVec2& min, const ImVec2& max);
		void DrawTree(ImDrawList* dl, const ImVec2& min, const ImVec2& max, bool hovered);
		void DrawCommit(ImDrawList* dl, int index, bool hovered);
		void DrawSetup(const ImVec2& min, const ImVec2& max);
		void DrawWorkPanel(const ImVec2& min, float height);
		void DrawDetailsPanel(const ImVec2& max, float height, float top);
		void DrawDialogs();
		void CommitMenu(int index);
		void FocusHead(bool animate);
		Cover& CoverOf(const std::string& hash);
		void Glow(ImDrawList* dl, const ImVec2& center, float radius, const ImVec4& color);
		ImVec4 LaneColor(int lane) const;
		ImVec2 ToScreen(const ImVec2& world) const;
		float BornScale(const std::string& hash) const;
		const GitCommit* Selected() const;

		std::filesystem::path m_Dir;
		std::string m_Name;
		GitState m_State;
		bool m_Loaded = false;
		std::future<GitState> m_Reading;
		bool m_ReadAgain = false;
		std::unique_ptr<Task> m_Task;
		std::string m_Status;
		bool m_StatusError = false;

		// Layout (index = commit index in m_State.Commits)
		std::vector<Placed> m_Placed;
		std::unordered_map<std::string, int> m_Index;
		std::unordered_map<std::string, double> m_Born;      // when each commit starts growing

		// Camera (world units = pixels at zoom 1)
		ImVec2 m_Cam{ 0, 0 }, m_CamTarget{ 0, 0 };
		float m_Zoom = 0.8f, m_ZoomTarget = 0.8f;
		ImVec2 m_Center{ 0, 0 };
		bool m_FirstFocus = true;
		float m_Time = 0.0f;

		std::string m_SelectedHash;
		std::vector<GitFile> m_Files;                        // of the selected commit
		std::future<std::vector<GitFile>> m_FilesFuture;
		std::string m_FilesOf;

		std::unordered_map<std::string, Cover> m_Covers;
		std::vector<std::string> m_CoverQueue;
		std::future<LoadedCover> m_CoverFuture;
		std::string m_CoverLoading;
		Ref<Texture2D> m_GlowTexture;

		// Work panel
		char m_Message[1024] = {};
		std::unordered_set<std::string> m_Excluded;
		bool m_UseLFS = false;
		char m_RemoteUrl[256] = {};

		// Dialogs
		enum class Dialog { None, Branch, Rename, Tag, Restore, DeleteBranch, Discard, Remote };
		Dialog m_Dialog = Dialog::None;
		bool m_OpenDialog = false;
		std::string m_DialogHash, m_DialogName;
		char m_Input[128] = {};
	};

}
