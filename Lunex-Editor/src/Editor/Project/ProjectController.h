#pragma once

/**
 * @file ProjectController.h
 * @brief Create, open and save projects. What the editor does with a loaded project (asset
 * folder of the panels, preferences, start scene) is its OnLoaded listener; messages for the
 * user go to OnMessage.
 */

#include "Core/Core.h"
#include "ProjectCopy.h"
#include "ProjectTemplates.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace Lunex {

	class Project;
	class SceneSession;

	class ProjectController {
	public:
		explicit ProjectController(SceneSession& scenes) : m_Scenes(scenes) {}

		std::function<void(const Ref<Project>&)> OnLoaded;                     // created or opened
		std::function<void(const std::string& message, bool error)> OnMessage;

		bool Create(const std::string& name, const std::filesystem::path& location, ProjectTemplate start = ProjectTemplate::Blank);
		bool Open(const std::filesystem::path& projectFile);
		// Shows that a project opens and runs the function that does it (empty: at once)
		// `work`, when there is any, is asked every frame how far it is (0..1) and what it does; `open` waits for its 1
		using Work = std::function<float(std::string& detail)>;
		std::function<void(const std::filesystem::path&, std::function<bool()> open, Work work)> Present;

		// As above, asking first when the scene has unsaved changes
		void RequestCreate(const std::string& name, const std::filesystem::path& location, ProjectTemplate start = ProjectTemplate::Blank);
		void RequestOpen(const std::filesystem::path& projectFile);
		void RequestOpenWithDialog();
		void Save();     // the edited scene too
		void SaveAs();   // asks where
		// Copies the project with its assets and goes on in the copy, in the scene that was open; what was not
		// saved goes to the copy only. A folder with other things in it gets a new one for the project
		void SaveAs(std::filesystem::path file);
		// The scene to show instead of the start scene, once (relative to the assets; empty: none)
		std::filesystem::path TakeSceneToShow() { return std::exchange(m_SceneToShow, {}); }

	private:
		void Report(const std::string& message, bool error = false) const { if (OnMessage) OnMessage(message, error); }

		bool OpenCopy(const std::filesystem::path& file);

		SceneSession& m_Scenes;
		std::filesystem::path m_SceneToShow;
		std::unique_ptr<ProjectCopy> m_Copy;
	};

}
