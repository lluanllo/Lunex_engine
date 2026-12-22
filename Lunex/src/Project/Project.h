#pragma once

#include "Core/Core.h"
#include <string>
#include <filesystem>
#include <vector>
#include <glm/glm.hpp>

namespace Lunex {
	
	/**
	 * InputBindingEntry - Stores a single key binding for serialization
	 */
	struct InputBindingEntry {
		int KeyCode = 0;
		int Modifiers = 0;
		std::string ActionName;
	};
	
	struct ProjectConfig {
		std::string Name = "Untitled";
		
		std::filesystem::path StartScene;
		std::filesystem::path AssetDirectory;
		std::filesystem::path ScriptModulePath;
		
		// Project settings
		uint32_t Width = 1280;
		uint32_t Height = 720;
		bool VSync = true;
		std::string RenderEngine = "Rasterizer";   // see Renderer/Pipeline/RenderPipeline.h
		
		// ? Input Bindings
		std::vector<InputBindingEntry> InputBindings;
		
		// Render, physics and editor options: sections of Settings/ProjectSettings.h
		
		// Serialization version
		uint32_t Version = 1;
	};
	
	class Project {
	public:
		Project() = default;
		~Project() = default;
		
		const std::string& GetName() const { return m_Config.Name; }
		void SetName(const std::string& name) { m_Config.Name = name; }
		
		const std::filesystem::path& GetProjectDirectory() const { return m_ProjectDirectory; }
		const std::filesystem::path& GetAssetDirectory() const { return m_AssetDirectory; }
		const std::filesystem::path& GetProjectPath() const { return m_ProjectPath; }
		
		std::filesystem::path GetAssetFileSystemPath(const std::filesystem::path& path) const;
		std::filesystem::path GetAssetRelativePath(const std::filesystem::path& path) const;
		
		ProjectConfig& GetConfig() { return m_Config; }
		const ProjectConfig& GetConfig() const { return m_Config; }
		
		static const std::filesystem::path& GetActiveProjectDirectory() {
			LNX_CORE_ASSERT(s_ActiveProject, "No active project!");
			return s_ActiveProject->GetProjectDirectory();
		}
		
		static const std::filesystem::path& GetActiveAssetDirectory() {
			LNX_CORE_ASSERT(s_ActiveProject, "No active project!");
			return s_ActiveProject->GetAssetDirectory();
		}
		
		static Ref<Project> GetActive() { return s_ActiveProject; }

		// A path stored in a scene or asset on disk. Relative paths are relative to the active project's assets;
		// paths that do not exist where they point (older scenes stored them relative to the editor's working
		// folder, or absolute on another disk) are found by their part after the last "Assets" folder.
		// Without a project, as they are
		static std::filesystem::path ResolveAssetPath(const std::filesystem::path& stored);
		// How a file writes the path of an asset: relative to the project's Assets when it is inside (so the project
		// can be moved, copied or shared), else as it is. ResolveAssetPath reads it back
		static std::string StoredAssetPath(const std::filesystem::path& path);

		// The part of the path after its last folder named like the asset folder ("Assets", any case), under the
		// active project's assets; empty if it has none or there is no project
		static std::filesystem::path AnchorToAssets(const std::filesystem::path& stored);
		
	private:
		ProjectConfig m_Config;
		
		std::filesystem::path m_ProjectDirectory;
		std::filesystem::path m_AssetDirectory;
		std::filesystem::path m_ProjectPath;
		
		inline static Ref<Project> s_ActiveProject;
		
		friend class ProjectSerializer;
		friend class ProjectManager;
	};
}
