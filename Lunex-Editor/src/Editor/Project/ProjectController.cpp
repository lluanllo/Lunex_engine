#include "stpch.h"
#include "ProjectController.h"

#include "Editor/Scene/SceneSession.h"
#include "Plugins/PluginManager.h"
#include "Project/Project.h"
#include "Project/ProjectManager.h"
#include "Project/ProjectSerializer.h"
#include "Renderer/Pipeline/RenderPipeline.h"
#include "Utils/PlatformUtils.h"

#include <chrono>
#include <thread>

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
		m_Scenes.Confirm([this, name, location, start] { Create(name, location, start); }, true);
	}

	void ProjectController::RequestOpen(const std::filesystem::path& projectFile) {
		m_Scenes.Confirm([this, projectFile] {
			if (Present) Present(projectFile, [this, projectFile] { return Open(projectFile); }, {});
			else Open(projectFile);
		}, true);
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
		if (!chosen.empty()) SaveAs(chosen);
	}

	void ProjectController::SaveAs(std::filesystem::path file) {
		namespace fs = std::filesystem;
		auto project = ProjectManager::GetActiveProject();
		if (!project || (m_Copy && !m_Copy->IsDone())) return;
		if (file.extension() != ".lunex") file += ".lunex";

		std::error_code error;
		const fs::path current = project->GetProjectDirectory();
		// Never saved, or another project file for the same folder: there is nothing to copy
		if (project->GetProjectPath().empty() || fs::equivalent(file.parent_path(), current, error)) {
			project->SetName(file.stem().string());
			if (project->GetProjectPath().empty()) project->GetConfig().AssetDirectory = "Assets";   // next to the project file
			if (ProjectManager::SaveActive(file)) Report("Project saved as: " + file.string());
			else Report("Failed to save project", true);
			return;
		}

		// Other things in the folder: the project gets its own, as a new one does
		if (!fs::is_empty(file.parent_path(), error) && !error) file = file.parent_path() / file.stem() / "project.lunex";
		if (fs::exists(file.parent_path(), error) && !fs::is_empty(file.parent_path(), error)) {
			Report("There is already something in " + file.parent_path().string() + ": choose another name", true);
			return;
		}

		m_Scenes.Stop();
		auto copy = std::make_unique<ProjectCopy>();
		std::string why;
		if (!copy->Start(current, project->GetProjectPath(), project->GetAssetDirectory(), file.parent_path(), why)) {
			Report("The project was not copied. " + why, true);
			return;
		}
		m_Copy = std::move(copy);
		if (Present) {
			Present(file, [this, file] { return OpenCopy(file); }, [this](std::string& detail) {
				const float progress = m_Copy->GetProgress(detail);
				return m_Copy->IsDone() ? 1.0f : std::min(progress, 0.99f);
			});
			return;
		}
		while (!m_Copy->IsDone()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
		OpenCopy(file);
	}

	bool ProjectController::OpenCopy(const std::filesystem::path& file) {
		const std::unique_ptr<ProjectCopy> copy = std::move(m_Copy);
		if (!copy || !copy->GetError().empty()) {
			Report("The project was not copied: " + (copy ? copy->GetError() : std::string()) + ". You are still in the one you had; what was copied is in " +
				file.parent_path().string(), true);
			return false;
		}
		auto project = ProjectManager::GetActiveProject();
		const std::filesystem::path assets = file.parent_path() / project->GetConfig().AssetDirectory;

		// The scene as it is now, saved or not
		std::filesystem::path scene;
		if (!m_Scenes.Path().empty()) scene = m_Scenes.Path().lexically_normal().lexically_relative(project->GetAssetDirectory().lexically_normal());
		if (scene.empty() || *scene.begin() == "..") {
			scene = std::filesystem::path("Scenes") / "Untitled.lunex";
			for (int i = 2; std::filesystem::exists(assets / scene); i++) scene = std::filesystem::path("Scenes") / ("Untitled " + std::to_string(i) + ".lunex");
			if (!m_Scenes.IsModified()) scene.clear();   // an empty one, just made
		}
		if (!scene.empty() && !m_Scenes.SaveTo(assets / scene)) {
			Report("The open scene could not be written to the copy", true);
			scene.clear();
		}

		const std::string name = project->GetName();
		project->SetName(file.stem() == "project" ? file.parent_path().filename().string() : file.stem().string());
		const bool written = ProjectSerializer(project).Serialize(file);
		project->SetName(name);   // the one that is left does not change
		if (!written) {
			Report("The project file of the copy could not be written: " + file.string(), true);
			return false;
		}
		m_SceneToShow = scene;
		if (!Open(file)) { m_SceneToShow.clear(); return false; }
		Report("Project saved as " + file.string() + ". From now on you work in the copy");
		return true;
	}

}
