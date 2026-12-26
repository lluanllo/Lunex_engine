#pragma once

/**
 * @file ProjectController.h
 * @brief Create, open and save projects. What the editor does with a loaded project (asset
 * folder of the panels, preferences, start scene) is its OnLoaded listener; messages for the
 * user go to OnMessage.
 */

#include "Core/Core.h"
#include "ProjectTemplates.h"

#include <filesystem>
#include <functional>
#include <string>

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
		std::function<void(const std::filesystem::path&, std::function<bool()>)> Present;

		// As above, asking first when the scene has unsaved changes
		void RequestCreate(const std::string& name, const std::filesystem::path& location, ProjectTemplate start = ProjectTemplate::Blank);
		void RequestOpen(const std::filesystem::path& projectFile);
		void RequestOpenWithDialog();
		void Save();     // the edited scene too
		void SaveAs();

	private:
		void Report(const std::string& message, bool error = false) const { if (OnMessage) OnMessage(message, error); }

		SceneSession& m_Scenes;
	};

}
