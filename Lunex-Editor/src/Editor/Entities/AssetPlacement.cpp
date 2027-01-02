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
		ImportModels({ path }, true);
	}

	void AssetPlacement::ImportModel(const std::filesystem::path& path) {
		ImportModels({ path }, false);
	}

	void AssetPlacement::ImportModels(const std::vector<std::filesystem::path>& paths, bool place) {
		std::vector<std::filesystem::path> models;
		std::string ignored;
		for (const auto& path : paths) {
			if (MeshImporter::IsSupported(path)) models.push_back(path);
			else ignored += (ignored.empty() ? "" : ", ") + path.filename().string();
		}
		if (!ignored.empty()) Report("Import", "Unsupported model format: " + ignored, true);
		if (models.empty()) return;
		auto project = ProjectManager::GetActiveProject();
		m_Importer.Open(std::move(models), project ? project->GetAssetDirectory() : g_AssetPath, place);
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
		if (m_Importer.GetImportedCount() <= 1) m_RowEnd.reset();
		if (!place || !CanPlace()) return;
		Entity entity = PlaceMesh(result.Asset);
		if (!entity) return;
		const float left = result.Asset->GetBoundsMin().x, width = result.Asset->GetBoundsMax().x - left;
		if (m_RowEnd) entity.GetComponent<TransformComponent>().Translation.x = *m_RowEnd + std::max(width * 0.1f, 0.1f) - left;
		m_RowEnd = entity.GetComponent<TransformComponent>().Translation.x + left + width;
	}

	void AssetPlacement::DropMeshAsset(const std::filesystem::path& path) {
		if (!CanPlace()) return;
		Ref<MeshAsset> mesh = MeshAsset::LoadShared(path);
		if (!mesh) { Report("Asset", "Failed to load mesh: " + path.filename().string(), true); return; }
		PlaceMesh(mesh);
	}

	Entity AssetPlacement::PlaceMesh(const Ref<MeshAsset>& mesh) {
		if (!mesh || !CanPlace()) return {};
		Entity entity = m_Entities.CreateMeshEntity(mesh);
		if (entity)
			Report("Scene", "Created mesh entity: " + entity.GetComponent<TagComponent>().Tag);
		return entity;
	}

	void AssetPlacement::DropNature(const std::filesystem::path& path) {
		if (!CanPlace()) return;
		if (Entity entity = m_Entities.CreateNatureEntity(path)) Report("Scene", "Planted: " + entity.GetName());
		else Report("Nature", "Failed to load " + path.filename().string(), true);
	}

	void AssetPlacement::DropHair(const std::filesystem::path& path, Entity host) {
		if (!CanPlace()) return;
		if (!host || !host.HasComponent<MeshComponent>()) { Report("Hair", "Hair grows on a mesh: drop it on one, or select one first", true); return; }
		if (Entity entity = m_Entities.CreateHairEntity(host, path)) Report("Scene", "Hair put on " + host.GetName() + ": " + entity.GetName());
		else Report("Hair", "Failed to load " + path.filename().string(), true);
	}

	void AssetPlacement::DropSimulation(const std::filesystem::path& path, const glm::vec3& at) {
		if (!CanPlace()) return;
		if (Entity entity = m_Entities.CreateSimulationEntity(path, at)) Report("Scene", "Simulation placed: " + entity.GetName());
		else Report("Simulation", "Failed to load " + path.filename().string(), true);
	}

	void AssetPlacement::DropPrefab(const std::filesystem::path& path) {
		if (!CanPlace()) return;
		if (m_Entities.InstantiatePrefab(path, glm::vec3(0.0f)))
			Report("Scene", "Instantiated prefab: " + path.stem().string());
		else
			Report("Prefab", "Failed to instantiate prefab: " + path.filename().string(), true);
	}

}
