#include "stpch.h"
#include "AssetPlacement.h"

#include "EntityOperations.h"
#include "Editor/Scene/SceneSession.h"
#include "Panels/MeshImportModal.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Assets/Mesh/MeshImporter.h"
#include "Scene/Components.h"
#include "Project/Project.h"
#include "Project/ProjectManager.h"

namespace Lunex {

	bool AssetPlacement::CanPlace() const {
		if (m_Scenes.IsEditing()) return true;
		LNX_LOG_WARN("Assets are placed in Edit mode only");
		return false;
	}

	void AssetPlacement::Report(const std::string& category, const std::string& message, bool error) const {
		if (error) LNX_LOG_ERROR("{0}", message);
		else LNX_LOG_INFO("{0}", message);
		if (OnMessage) OnMessage(category, message, error);
	}

	void AssetPlacement::DropModel(const std::filesystem::path& path) {
		if (!MeshImporter::IsSupported(path)) {
			Report("Import", "Unsupported model format: " + path.extension().string(), true);
			return;
		}
		auto project = ProjectManager::GetActiveProject();
		m_Importer.Open(path, project ? project->GetAssetDirectory() : g_AssetPath, true);
	}

	void AssetPlacement::ImportModel(const std::filesystem::path& path) {
		auto project = ProjectManager::GetActiveProject();
		m_Importer.Open(path, project ? project->GetAssetDirectory() : g_AssetPath, false);
	}

	void AssetPlacement::ReimportMesh(const std::filesystem::path& path) {
		m_Importer.OpenReimport(path);
	}

	void AssetPlacement::OnImported(const MeshImportResult& result, bool place) {
		if (!result.Asset) return;
		Report("Import", (result.Replaced ? "Reimported " : "Imported ") + result.OutputPath.filename().string());
		if (result.Replaced) {
			if (const uint32_t count = m_Entities.ReplaceMeshAsset(result.Asset))
				Report("Scene", std::to_string(count) + " entit" + (count == 1 ? "y uses" : "ies use") + " the new import");
		}
		if (place) PlaceMesh(result.Asset);
	}

	void AssetPlacement::DropMeshAsset(const std::filesystem::path& path) {
		if (!CanPlace()) return;
		Ref<MeshAsset> mesh = MeshAsset::LoadFromFile(path);
		if (!mesh) { Report("Asset", "Failed to load mesh: " + path.filename().string(), true); return; }
		PlaceMesh(mesh);
	}

	void AssetPlacement::PlaceMesh(const Ref<MeshAsset>& mesh) {
		if (!mesh || !CanPlace()) return;
		if (Entity entity = m_Entities.CreateMeshEntity(mesh))
			Report("Scene", "Created mesh entity: " + entity.GetComponent<TagComponent>().Tag);
	}

	void AssetPlacement::DropPrefab(const std::filesystem::path& path) {
		if (!CanPlace()) return;
		if (m_Entities.InstantiatePrefab(path, glm::vec3(0.0f)))
			Report("Scene", "Instantiated prefab: " + path.stem().string());
		else
			Report("Prefab", "Failed to instantiate prefab: " + path.filename().string(), true);
	}

}
