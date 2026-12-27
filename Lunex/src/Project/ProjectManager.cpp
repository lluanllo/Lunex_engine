#include "stpch.h"
#include "ProjectManager.h"
#include "ProjectSerializer.h"
#include "Settings/ProjectSettings.h"

#include "Log/Log.h"
#include "Assets/Core/AssetDatabase.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Plugins/PluginManager.h"
#include <filesystem>

namespace Lunex {
	// ============================================================================
	// STATIC ASSET DATABASE INSTANCE
	// ============================================================================
	static AssetDatabase s_AssetDatabase;
	
	// ============================================================================
	// ASSET DATABASE INITIALIZATION
	// ============================================================================
	
	static void InitializeAssetDatabase(Ref<Project> project) {
		if (!project) {
			LNX_LOG_ERROR("Cannot initialize AssetDatabase - project is null");
			return;
		}
		
		// Initialize AssetDatabase
		// This will:
		// - Create .lnxast if it doesn't exist (and scan all assets)
		// - Load .lnxast if it exists
		s_AssetDatabase.Initialize(project->GetProjectDirectory(), project->GetAssetDirectory());
		
		LNX_LOG_INFO("AssetDatabase initialized with {0} assets", s_AssetDatabase.GetAssetCount());
	}
	
	static bool HasScenes(const std::filesystem::path& assets) {
		std::error_code error;
		for (std::filesystem::recursive_directory_iterator it(assets, error), end; !error && it != end; it.increment(error))
			if (it->path().extension() == ".lunex") return true;
		return false;
	}

	// ============================================================================
	// PROJECT MANAGEMENT
	// ============================================================================
	
	Ref<Project> ProjectManager::New() {
		Plugins::UnloadAll();
		MaterialRegistry::Get().ForgetProject();
		Project::s_ActiveProject = CreateRef<Project>();
		ProjectSettings::LoadDefaults();
		return Project::s_ActiveProject;
	}
	
	Ref<Project> ProjectManager::Load(const std::filesystem::path& path) {
		Ref<Project> project = CreateRef<Project>();
		
		ProjectSerializer serializer(project);
		if (!serializer.Deserialize(path)) {
			LNX_LOG_ERROR("Failed to load project: {0}", path.string());
			return nullptr;
		}
		
		project->m_ProjectPath = path;
		project->m_ProjectDirectory = path.parent_path();
		project->m_AssetDirectory = project->m_ProjectDirectory / project->m_Config.AssetDirectory;
		
		// Verify project structure
		if (!std::filesystem::exists(project->m_AssetDirectory)) {
			LNX_LOG_WARN("Asset directory not found, creating: {0}", project->m_AssetDirectory.string());
			CreateProjectDirectories(project->m_ProjectDirectory);
		}
		
		// ? Initialize AssetDatabase (auto-creates if missing, loads if exists)
		InitializeAssetDatabase(project);
		
		MaterialRegistry::Get().ForgetProject();
		Project::s_ActiveProject = project;
		LNX_LOG_INFO("Project loaded: {0}", project->m_Config.Name);
		LNX_LOG_INFO("  Project Directory: {0}", project->m_ProjectDirectory.string());
		LNX_LOG_INFO("  Asset Directory: {0}", project->m_AssetDirectory.string());
		// Its plugins (Assets/Plugins): compiled when they changed, and loaded
		Plugins::LoadProject(project->m_AssetDirectory);
		
		return Project::s_ActiveProject;
	}
	
	bool ProjectManager::SaveActive(const std::filesystem::path& path) {
		if (!Project::s_ActiveProject) {
			LNX_LOG_ERROR("No active project to save!");
			return false;
		}
		
		const bool isNew = !std::filesystem::exists(path);
		
		// Update project paths
		Project::s_ActiveProject->m_ProjectPath = path;
		Project::s_ActiveProject->m_ProjectDirectory = path.parent_path();
		
		// Create project directories if they don't exist
		CreateProjectDirectories(Project::s_ActiveProject->m_ProjectDirectory);
		
		// Update asset directory path in project
		Project::s_ActiveProject->m_AssetDirectory = 
			Project::s_ActiveProject->m_ProjectDirectory / Project::s_ActiveProject->m_Config.AssetDirectory;
		
		// A project that starts, and brings no scene, gets one to start from. Never again: whoever deletes it wants it gone
		if (isNew && !HasScenes(Project::s_ActiveProject->m_AssetDirectory)) CreateDefaultScene(Project::s_ActiveProject->m_ProjectDirectory);
		
		ProjectSerializer serializer(Project::s_ActiveProject);
		if (!serializer.Serialize(path)) {
			LNX_LOG_ERROR("Failed to save project: {0}", path.string());
			return false;
		}
		
		// ? Initialize AssetDatabase for new project (scans default scene and assets)
		InitializeAssetDatabase(Project::s_ActiveProject);
		
		LNX_LOG_INFO("Project saved successfully: {0}", path.string());
		return true;
	}
	
	bool ProjectManager::CreateProjectDirectories(const std::filesystem::path& projectPath) {
		// Create project root
		if (!std::filesystem::exists(projectPath)) {
			std::filesystem::create_directories(projectPath);
		}
		
		// Create standard Unity-like folder structure
		std::filesystem::path assetsPath = projectPath / "Assets";
		std::filesystem::create_directories(assetsPath);
		std::filesystem::create_directories(assetsPath / "Scenes");
		std::filesystem::create_directories(assetsPath / "Scripts");
		std::filesystem::create_directories(assetsPath / "Textures");
		std::filesystem::create_directories(assetsPath / "Models");
		std::filesystem::create_directories(assetsPath / "Materials");
		std::filesystem::create_directories(assetsPath / "MeshAssets");  // For .lumesh files
		std::filesystem::create_directories(assetsPath / "Shaders");
		std::filesystem::create_directories(assetsPath / "Audio");
		std::filesystem::create_directories(assetsPath / "Prefabs");
		
		LNX_LOG_INFO("Project directories created at: {0}", projectPath.string());
		return true;
	}

	void ProjectManager::CreateDefaultScene(const std::filesystem::path& projectPath) {
		std::filesystem::path scenePath = projectPath / "Assets" / "Scenes" / "SampleScene.lunex";
		
		// Don't overwrite if scene already exists
		if (std::filesystem::exists(scenePath))
			return;
		
		// Create default scene YAML content
		std::string sceneContent = R"(Scene: SampleScene
Version: 3
Entities:
  - Entity: 2207194862773423064
    TagComponent:
      Tag: Point Light
    TransformComponent:
      Translation: [0, 2, 2.7]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    LightComponent:
      Type: 1
      Color: [1, 1, 1]
      Intensity: 1
      Range: 10
      Attenuation: [1, 0.09, 0.032]
      InnerConeAngle: 12.5
      OuterConeAngle: 17.5
      CastShadows: true
  - Entity: 13952283562700553889
    TagComponent:
      Tag: Main Camera
    TransformComponent:
      Translation: [3.6729867, 1.5245061, 4.00342]
      Rotation: [-0.273, 0.78539824, 0]
      Scale: [1, 1, 1]
    CameraComponent:
      Camera:
        ProjectionType: 0
        PerspectiveFOV: 0.7853982
        PerspectiveNear: 0.01
        PerspectiveFar: 1000
        OrthographicSize: 10
        OrthographicNear: -1
        OrthographicFar: 1
      Primary: true
      FixedAspectRatio: false
  - Entity: 11697999568453830733
    TagComponent:
      Tag: Cube
    TransformComponent:
      Translation: [0, 0, 0]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    MeshComponent:
      Type: 0
      FilePath: ""
      Color: [1, 1, 1, 1]
    MaterialComponent:
      Color: [1, 1, 1, 1]
      Metallic: 0
      Roughness: 0.5
      Specular: 0.5
      EmissionColor: [0, 0, 0]
      EmissionIntensity: 0
)";
		
		// Write scene file
		std::ofstream sceneFile(scenePath);
		sceneFile << sceneContent;
		sceneFile.close();
		
		// Update project config to use this scene as start scene
		if (Project::s_ActiveProject) {
			Project::s_ActiveProject->m_Config.StartScene = "Scenes/SampleScene.lunex";
		}
		
		LNX_LOG_INFO("Default scene created: {0}", scenePath.string());
	}
	
	// ============================================================================
	// ASSET DATABASE ACCESS
	// ============================================================================
	
	AssetDatabase& ProjectManager::GetAssetDatabase() {
		return s_AssetDatabase;
	}
	
	// ============================================================================
	// ASSET DATABASE UTILITIES
	// ============================================================================
	
	void ProjectManager::RefreshAssetDatabase() {
		if (Project::s_ActiveProject) {
			if (s_AssetDatabase.ScanAssets()) s_AssetDatabase.SaveDatabase();
		}
	}

} // namespace Lunex
