#include "stpch.h"
#include "DecalMaterials.h"

#include "Assets/Materials/MaterialAsset.h"
#include "Log/Log.h"
#include "Project/Project.h"
#include "Project/ProjectManager.h"

namespace Lunex::DecalMaterials {

	std::string OfProject(const DecalLooks::Look& look) {
		if (!Project::GetActive()) return {};
		std::string name = look.Name;
		std::erase(name, ' ');
		const std::string stored = "Materials/Decals/" + name + ".lumat";
		const std::filesystem::path path = Project::GetActiveAssetDirectory() / stored;
		if (std::filesystem::exists(path)) return stored;
		std::error_code error;
		std::filesystem::create_directories(path.parent_path(), error);
		if (!DecalLooks::Create(look)->SaveToFile(path)) {
			LNX_LOG_ERROR("Could not write the material {0}", stored);
			return {};
		}
		ProjectManager::RefreshAssetDatabase();
		return stored;
	}

}
