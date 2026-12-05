#pragma once

#include "Project.h"

#include <string>

namespace Lunex {

	/**
	 * ProjectSerializer - The project file: name, scenes, window, input bindings, then one entry
	 * per settings section (Project/Settings/ProjectSettings.h)
	 */
	class ProjectSerializer {
	public:
		ProjectSerializer(Ref<Project> project);

		bool Serialize(const std::filesystem::path& filepath);
		bool Deserialize(const std::filesystem::path& filepath);
		// What Serialize writes (autosave compares it with the file)
		std::string SerializeToString() const;

	private:
		Ref<Project> m_Project;
	};
}
