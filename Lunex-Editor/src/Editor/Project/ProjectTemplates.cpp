#include "stpch.h"
#include "ProjectTemplates.h"

#include "Plugins/PluginManager.h"

#include <cctype>

namespace Lunex::ProjectTemplates {

	const std::vector<ProjectTemplateInfo>& All() {
		static const std::vector<ProjectTemplateInfo> s_All = {
			{ ProjectTemplate::DayAndNight, "Day and Night", "Sky with sun, moon, stars and clouds, a ground and some shapes" },
			{ ProjectTemplate::Blank,       "Blank",         "A camera and a light" },
			{ ProjectTemplate::Plugin,      "Plugin",        "A C++ plugin with its command, node and menu item, to use in other projects" },
		};
		return s_All;
	}

	bool WriteScene(ProjectTemplate id, const std::filesystem::path& projectDirectory, std::string& error) {
		if (id != ProjectTemplate::DayAndNight) return true;   // the one the project makes
		const std::filesystem::path scene = projectDirectory / "Assets" / "Scenes" / "SampleScene.lunex";
		std::error_code ec;
		std::filesystem::create_directories(scene.parent_path(), ec);
		if (std::filesystem::copy_file("Resources/Templates/DayAndNight.lunex", scene, std::filesystem::copy_options::skip_existing, ec) || !ec) return true;
		error = "The scene of the template could not be copied: " + ec.message();
		return false;
	}

	bool AddContent(ProjectTemplate id, const std::string& projectName, std::string& error) {
		if (id != ProjectTemplate::Plugin) return true;
		std::string name;
		for (char c : projectName)
			if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') name += c;
		if (name.empty() || std::isdigit(static_cast<unsigned char>(name[0]))) name = "Plugin" + name;
		return Plugins::Create(name, error);
	}

}
