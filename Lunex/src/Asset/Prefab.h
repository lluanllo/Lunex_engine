#pragma once

/**
 * @file Prefab.h
 * @brief DEPRECATED: Prefab will move to Assets/Prefabs/
 */

#include "Assets/Core/Asset.h"
#include "Scene/Scene.h"

#include <glm/glm.hpp>
#include <string>
#include <vector>
#include <filesystem>

namespace Lunex {

	// Forward declarations
	class Scene;
	class Entity;

	// ============================================================================
	// PREFAB COMPONENT DATA
	// Serializable structure for storing component data
	// ============================================================================
	struct PrefabComponentData {
		std::string ComponentType;
		std::string SerializedData;  // YAML string of component data
	};

	// ============================================================================
	// PREFAB ENTITY DATA
	// Stores all data needed to recreate an entity
	// ============================================================================
	struct PrefabEntityData {
		UUID EntityID;
		std::string Tag;
		std::vector<PrefabComponentData> Components;
		
		// Hierarchy data (relative to prefab root)
		UUID LocalParentID = 0;  // Parent within the prefab (0 = root)
		std::vector<UUID> LocalChildIDs;
	};

	// Mesh asset of an entity of a prefab (empty = it has none)
	std::string PrefabMeshAssetPath(const PrefabEntityData& entity);

	// ============================================================================
	// PREFAB METADATA
	// Lightweight info about the prefab
	// ============================================================================
	struct PrefabMetadata {
		std::string Name;
		std::string Description;
		uint32_t EntityCount = 0;
		std::filesystem::file_time_type LastModified;
		
		// Preview/thumbnail info (future)
		glm::vec3 BoundsMin = glm::vec3(0.0f);
		glm::vec3 BoundsMax = glm::vec3(0.0f);
	};

	// ============================================================================
	// PREFAB ASSET
	// Reusable entity template that can be instantiated in scenes
	// ============================================================================
	class Prefab : public Asset {
	public:
		Prefab();
		Prefab(const std::string& name);
		virtual ~Prefab() = default;

		// ========== ASSET INTERFACE ==========
		virtual AssetType GetType() const override { return AssetType::Prefab; }
		virtual bool SaveToFile(const std::filesystem::path& path) override;

		// ========== STATIC FACTORY METHODS ==========
		
		// Create a prefab from an entity (and optionally its children). Its entities get IDs of
		// their own; `prefabIDs` receives which one each scene entity got
		static Ref<Prefab> CreateFromEntity(Entity entity, bool includeChildren = true, std::unordered_map<uint64_t, uint64_t>* prefabIDs = nullptr);
		
		// Load a prefab from file
		static Ref<Prefab> LoadFromFile(const std::filesystem::path& path);

		// ========== PREFAB OPERATIONS ==========
		
		// Instantiate the prefab in a scene at given position
		// Returns the root entity of the instantiated prefab
		// `link`: the copy stays linked to the file (Asset/PrefabLinks.h); the editor's placements only
		Entity Instantiate(const Ref<Scene>& scene, const glm::vec3& position = glm::vec3(0.0f), bool link = false);
		
		// The file, read once and again when it changes. Null: not found
		static Ref<Prefab> Shared(const std::filesystem::path& path);
		// A prefab file placed in a scene (rotation in degrees, added to its own). Empty: not found
		static Entity Spawn(Scene& scene, const std::string& path, const glm::vec3& position, const glm::vec3& rotation = glm::vec3(0.0f));

		// Instantiate as child of another entity
		Entity InstantiateAsChild(const Ref<Scene>& scene, Entity parent, const glm::vec3& localPosition = glm::vec3(0.0f));

		// ========== METADATA ==========
		
		const PrefabMetadata& GetPrefabMetadata() const { return m_Metadata; }
		void SetDescription(const std::string& description) { m_Metadata.Description = description; MarkDirty(); }
		uint32_t GetEntityCount() const { return m_Metadata.EntityCount; }

		// ========== ENTITY DATA ACCESS ==========
		
		const std::vector<PrefabEntityData>& GetEntityData() const { return m_EntityData; }
		UUID GetRootEntityID() const { return m_RootEntityID; }

		// ========== VALIDATION ==========
		
		bool IsValid() const { return !m_EntityData.empty(); }
		bool HasHierarchy() const { return m_EntityData.size() > 1; }
		// Files of older formats cannot: saving them again (Create Prefab) makes them linkable
		bool CanBeLinked() const;
		void SetEntityData(std::vector<PrefabEntityData> entities) {
			m_EntityData = std::move(entities);
			m_Metadata.EntityCount = static_cast<uint32_t>(m_EntityData.size());
			MarkDirty();
		}

	private:
		// Serialize entity and its components to PrefabEntityData
		void SerializeEntityToData(Entity entity, bool isRoot);
		
		// Recursively serialize entity hierarchy
		void SerializeEntityHierarchy(Entity entity, UUID parentLocalID);
		
		// Create entity from PrefabEntityData
		Entity DeserializeEntityFromData(const Ref<Scene>& scene, const PrefabEntityData& data, 
										std::unordered_map<UUID, Entity>& idMapping);
		
		// Apply transform offset to instantiated entity
		void ApplyTransformOffset(Entity entity, const glm::vec3& offset);
		
		// Helper to get reference scene for serialization
		Scene* GetEntityScene(Entity entity) const;

	private:
		PrefabMetadata m_Metadata;
		std::vector<PrefabEntityData> m_EntityData;
		UUID m_RootEntityID = 0;
		// Of a file older than scene format 3: its children inherited the position of their parent only
		bool m_PositionOnlyChildren = false;
		
		// Original root entity's transform (for offset calculation during instantiation)
		glm::vec3 m_OriginalRootPosition = glm::vec3(0.0f);
		glm::vec3 m_OriginalRootRotation = glm::vec3(0.0f);
		glm::vec3 m_OriginalRootScale = glm::vec3(1.0f);
	};

}
