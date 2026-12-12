#include "stpch.h"
#include "ProjectAutosave.h"

#include "Project/ProjectManager.h"
#include "Project/ProjectSerializer.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		constexpr float kInterval = 0.5f;   // seconds

		// Text of the active saved project (empty: none, or never saved to a file)
		std::string ActiveProjectText() {
			Ref<Project> project = ProjectManager::GetActiveProject();
			if (!project || project->GetProjectPath().empty()) return {};
			return ProjectSerializer(project).SerializeToString();
		}
	}

	void ProjectAutosave::Reset() {
		m_Saved = ActiveProjectText();
		m_Elapsed = 0.0f;
	}

	void ProjectAutosave::Update(Timestep ts, bool paused) {
		if (paused) { m_Elapsed = 0.0f; return; }
		m_Elapsed += ts;
		// A slider being dragged is saved when it is let go
		if (m_Elapsed < kInterval || ImGui::IsAnyItemActive()) return;
		m_Elapsed = 0.0f;

		const std::string text = ActiveProjectText();
		if (text.empty() || text == m_Saved) return;
		if (m_Saved.empty()) { m_Saved = text; return; }   // first look at this project
		if (ProjectManager::SaveActive(ProjectManager::GetActiveProject()->GetProjectPath())) m_Saved = text;
	}

}
