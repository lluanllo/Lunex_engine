#include "stpch.h"
#include "ProjectPage.h"

#include "Panels/Settings/SettingsSection.h"
#include "Project/ProjectManager.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex {

	namespace {
		// Every scene of the assets, relative to them
		std::vector<std::string> ListScenes(const std::filesystem::path& assets) {
			std::vector<std::string> scenes;
			std::error_code error;
			for (std::filesystem::recursive_directory_iterator it(assets, std::filesystem::directory_options::skip_permission_denied, error), end;
				it != end && !error; it.increment(error)) {
				// The project file has the same extension
				if (it->path().extension() != ".lunex" || it->path().filename() == "project.lunex") continue;
				const auto relative = std::filesystem::relative(it->path(), assets, error);
				if (!error) scenes.push_back(relative.generic_string());
			}
			std::sort(scenes.begin(), scenes.end());
			return scenes;
		}
	}

	void ProjectPage::Draw(const SettingsContext& context) {
		const auto project = ProjectManager::GetActiveProject();
		if (!project || project->GetProjectPath().empty()) {
			ImGui::TextDisabled("Open a project first");
			return;
		}
		if (Settings::BeginSection("Game")) {
			// Written into the project file by ProjectAutosave
			std::filesystem::path& start = project->GetConfig().StartScene;
			const std::string current = start.empty() ? std::string("(none)") : start.generic_string();
			ImGui::TextUnformatted("Start scene");
			ImGui::SetNextItemWidth(-1.0f);
			if (ImGui::BeginCombo("##startScene", current.c_str())) {
				if (ImGui::IsWindowAppearing()) m_Scenes = ListScenes(project->GetAssetDirectory());
				for (const std::string& scene : m_Scenes)
					if (ImGui::Selectable(scene.c_str(), scene == current)) start = scene;
				ImGui::EndCombo();
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Opened with the project, and the first scene of the game (a build profile can override it)");
			Settings::EndSection();
		}
		m_LoadingScreen.Draw(context.OnOpenScene);
	}

}
