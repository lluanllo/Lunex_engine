#pragma once

/**
 * @file ProjectTemplates.h
 * @brief What a new project starts with. The folders, the project file and the scene are the same
 * for all; a template changes the scene, or adds something to work on.
 */

#include <filesystem>
#include <string>
#include <vector>

namespace Lunex {

	enum class ProjectTemplate { Blank, DayAndNight, Plugin };

	struct ProjectTemplateInfo {
		ProjectTemplate Id;
		const char* Name;
		const char* Description;
	};

	namespace ProjectTemplates {
		const std::vector<ProjectTemplateInfo>& All();
		// Before the project is saved for the first time: its start scene, when it is not the default one
		bool WriteScene(ProjectTemplate id, const std::filesystem::path& projectDirectory, std::string& error);
		// Once the project is open: the plugin of a plugin project, called like it
		bool AddContent(ProjectTemplate id, const std::string& projectName, std::string& error);
	}

}
