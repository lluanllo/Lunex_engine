#include "stpch.h"
#include "ProjectController.h"

#include "Editor/Scene/SceneSession.h"
#include "Plugins/PluginManager.h"
#include "Project/Project.h"
#include "Project/ProjectManager.h"
#include "Renderer/Pipeline/RenderPipeline.h"
#include "Utils/PlatformUtils.h"

namespace Lunex {

	namespace {
		constexpr const char* kProjectFilter = "Lunex Project (*.lunex)\0*.lunex\0";
	}

	bool ProjectController::Create(const std::string& name, const std::filesystem::path& location, ProjectTemplate start) {
		const std::filesystem::path projectFile = location / name / "project.lunex";

		Ref<Project> project = ProjectManager::New();
		project->SetName(name);
		auto& config = project->GetConfig();
		config.AssetDirectory = "Assets";
		config.Width = 1920;
		config.Height = 1080;
		config.VSync = true;
		config.StartScene = "Scenes/SampleScene.lunex";

		std::string error;
		if (!ProjectTemplates::WriteScene(start, projectFile.parent_path(), error)) Report(error, true);
		// Saving creates the folders, and the default scene when there is none
		if (!ProjectManager::SaveActive(projectFile)) {
			LNX_LOG_ERROR("Failed to create project");
			Report("Failed to create project: " + name, true);
			return false;
		}
		Plugins::LoadProject(project->GetAssetDirectory());   // where plugins are made from now on
		if (!ProjectTemplates::AddContent(start, name, error)) Report("The plugin could not be made: " + error, true);
		if (OnLoaded) OnLoaded(project);
		Report("Project created: " + name);
		LNX_LOG_INFO("Project created successfully at: {0}", projectFile.parent_path().string());
		return true;
	}

	bool ProjectController::Open(const std::filesystem::path& projectFile) {
		m_Scenes.Stop();
		if (projectFile.extension().string() != ".lunex") {
			LNX_LOG_WARN("Could not load {0} - not a project file", projectFile.filename().string());
			Report("Failed to open project: Not a .lunex file", true);
			return false;
		}
		Ref<Project> project = ProjectManager::Load(projectFile);
		if (!project) {
			Report("Failed to load project: " + projectFile.string(), true);
			return false;
		}
		RenderPipelineRegistry::SetRequested(RenderEngineFromString(project->GetConfig().RenderEngine));
		if (OnLoaded) OnLoaded(project);
		Report("Project opened: " + project->GetName());
		return true;
	}

	void ProjectController::RequestCreate(const std::string& name, const std::filesystem::path& location, ProjectTemplate start) {
		m_Scenes.Confirm([this, name, location, start] { Create(name, location, start); });
	}

	void ProjectController::RequestOpen(const std::filesystem::path& projectFile) {
		m_Scenes.Confirm([this, projectFile] {
			if (Present) Present(projectFile, [this, projectFile] { return Open(projectFile); });
			else Open(projectFile);
		});
	}

	void ProjectController::RequestOpenWithDialog() {
		const std::string path = FileDialogs::OpenFile(kProjectFilter);
		if (!path.empty()) RequestOpen(path);
	}

	void ProjectController::Save() {
		auto project = ProjectManager::GetActiveProject();
		if (!project) {
			LNX_LOG_ERROR("No active project!");
			Report("No active project to save", true);
			return;
		}
		if (project->GetProjectPath().empty()) {
			SaveAs();
			return;
		}
		if (!m_Scenes.Path().empty()) m_Scenes.Save();
		if (ProjectManager::SaveActive(project->GetProjectPath())) Report("Project saved: " + project->GetName());
		else Report("Failed to save project", true);
	}

	void ProjectController::SaveAs() {
		auto project = ProjectManager::GetActiveProject();
		if (!project) {
			LNX_LOG_ERROR("No active project!");
			return;
		}
		const std::string chosen = FileDialogs::SaveFile(kProjectFilter);
		if (chosen.empty()) return;

		std::filesystem::path path(chosen);
		if (path.extension() != ".lunex") path += ".lunex";
		project->SetName(path.stem().string());
		project->GetConfig().AssetDirectory = "Assets";   // next to the project file

		if (ProjectManager::SaveActive(path)) Report("Project saved as: " + path.string());
		else Report("Failed to save project", true);
	}

}
