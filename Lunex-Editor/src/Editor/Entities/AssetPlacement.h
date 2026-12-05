#pragma once

/**
 * @file AssetPlacement.h
 * @brief Assets dropped on the viewport become entities of the edited scene: source models go
 * through the mesh import dialog first, .lumesh files become a mesh entity, prefabs are
 * instantiated. The new entity is selected. Nothing is placed while the scene runs.
 */

#include "Core/Core.h"

#include <filesystem>
#include <functional>
#include <string>

namespace Lunex {

	class SceneSession;
	class EntityOperations;
	class MeshImportModal;
	class MeshAsset;

	class AssetPlacement {
	public:
		AssetPlacement(const SceneSession& scenes, EntityOperations& entities, MeshImportModal& importer)
			: m_Scenes(scenes), m_Entities(entities), m_Importer(importer) {}

		// For the console (category, text, error)
		std::function<void(const std::string& category, const std::string& message, bool error)> OnMessage;

		void DropModel(const std::filesystem::path& path);       // .fbx / .gltf / .obj ...: import dialog
		void DropMeshAsset(const std::filesystem::path& path);   // .lumesh
		void DropPrefab(const std::filesystem::path& path);      // .luprefab, at the origin
		void PlaceMesh(const Ref<MeshAsset>& mesh);               // what the import dialog produced

	private:
		bool CanPlace() const;
		void Report(const std::string& category, const std::string& message, bool error = false) const;

		const SceneSession& m_Scenes;
		EntityOperations& m_Entities;
		MeshImportModal& m_Importer;
	};

}
