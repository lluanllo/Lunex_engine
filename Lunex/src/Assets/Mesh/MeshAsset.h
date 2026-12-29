#pragma once

/**
 * @file MeshAsset.h
 * @brief Mesh asset for 3D models
 * 
 * Part of the Unified Assets System
 */

#include "Assets/Core/Asset.h"
#include "Resources/Mesh/Model.h"
#include "Resources/Mesh/Mesh.h"

#include <glm/glm.hpp>
#include <vector>
#include <string>

namespace YAML {
	class Emitter;
	class Node;
}

namespace Lunex {

	// ============================================================================
	// MESH IMPORT SETTINGS
	// ============================================================================
	// Physics given to the entities placed with a mesh asset
	enum class MeshCollision : int {
		None = 0,
		Static,    // static body, triangle mesh collider: scenery
		Dynamic,   // dynamic body, convex hull collider: props
	};

	// Kept in the .lumesh: a reimport and every load of the asset use them
	struct MeshImportSettings {
		// Baked into the vertices
		float Scale = 1.0f;
		glm::vec3 Rotation = { 0.0f, 0.0f, 0.0f };      // degrees
		glm::vec3 Translation = { 0.0f, 0.0f, 0.0f };
		
		bool FlipUVs = false;
		bool GenerateNormals = true;
		bool GenerateTangents = true;
		bool OptimizeMesh = true;
		// Joins vertices that are the same. Off in the assets made before it was there: what was painted on
		// them (weights, shapes) goes by the number of the vertex
		bool WeldVertices = true;

		// Node materials (.lumat) made from the file's materials, in Materials/<model> next to it
		bool ImportMaterials = true;
		// Lights of the file become child entities of the entities placed with this mesh
		bool ImportLights = true;

		MeshCollision Collision = MeshCollision::None;

		glm::mat4 GetTransform() const;
		ModelImportOptions ToModelOptions() const;
	};

	// ============================================================================
	// MESH METADATA
	// ============================================================================
	struct MeshMetadata {
		uint32_t VertexCount = 0;
		uint32_t IndexCount = 0;
		uint32_t TriangleCount = 0;
		uint32_t SubmeshCount = 0;
		
		glm::vec3 BoundsMin = { 0.0f, 0.0f, 0.0f };
		glm::vec3 BoundsMax = { 0.0f, 0.0f, 0.0f };
		glm::vec3 BoundsCenter = { 0.0f, 0.0f, 0.0f };
		float BoundsRadius = 0.0f;
		
		size_t VertexBufferSize = 0;
		size_t IndexBufferSize = 0;
		
		std::vector<std::string> MaterialNames;
	};

	// ============================================================================
	// MESH ASSET (.lumesh)
	// ============================================================================
	class MeshAsset : public Asset {
	public:
		MeshAsset();
		MeshAsset(const std::string& name);
		~MeshAsset() = default;

		// Asset interface
		AssetType GetType() const override { return AssetType::Mesh; }
		static AssetType StaticType() { return AssetType::Mesh; }

		// Source file
		bool HasValidSource() const;
		bool NeedsReimport() const;
		
		// Import settings
		const MeshImportSettings& GetImportSettings() const { return m_ImportSettings; }
		void SetImportSettings(const MeshImportSettings& settings) { m_ImportSettings = settings; m_Prepared = nullptr; MarkDirty(); }

		// Mesh metadata
		const MeshMetadata& GetMetadata() const { return m_Metadata; }
		
		uint32_t GetVertexCount() const { return m_Metadata.VertexCount; }
		uint32_t GetTriangleCount() const { return m_Metadata.TriangleCount; }
		uint32_t GetSubmeshCount() const { return m_Metadata.SubmeshCount; }
		
		glm::vec3 GetBoundsMin() const { return m_Metadata.BoundsMin; }
		glm::vec3 GetBoundsMax() const { return m_Metadata.BoundsMax; }
		glm::vec3 GetBoundsCenter() const { return m_Metadata.BoundsCenter; }
		float GetBoundsRadius() const { return m_Metadata.BoundsRadius; }

		// Runtime model
		Ref<Model> GetModel();
		bool IsModelLoaded() const { return m_Model != nullptr; }
		void ReloadModel();
		void UnloadModel();

		// Serialization
		bool SaveToFile(const std::filesystem::path& path) override;
		static Ref<MeshAsset> LoadFromFile(const std::filesystem::path& path);
		// The same asset, with the same model, for everyone that uses the file: it is read once while someone
		// holds it, and again when the .lumesh or its source change on disk. Not to be edited: to change the
		// settings of an asset, LoadFromFile. To write into the meshes, CreateOwnModel
		static Ref<MeshAsset> LoadShared(const std::filesystem::path& path);
		// The assets of these files with their models read and ready, in parallel on the job workers
		// (assimp and the model cache; no GPU): the model is made when it is first asked for. LoadShared
		// gives these same assets while the caller holds them
		static std::vector<Ref<MeshAsset>> Preload(const std::vector<std::filesystem::path>& paths);
		// The two halves of Preload, for who does not wait. ReadAhead: what reads the model's data, on any thread (null:
		// it has its model already). Accept: takes that data for the next GetModel, unless it got its model meanwhile
		std::function<Ref<ModelData>()> ReadAhead() const;
		// The same reading for a source that has no asset yet (empty: the file does not exist). Called on the
		// main thread; the function it gives runs on any thread
		static std::function<Ref<ModelData>()> Reader(const std::filesystem::path& sourcePath, const MeshImportSettings& settings);
		void Accept(Ref<ModelData> data);
		// A model that nobody else has (skeletons made in the engine, painted weights, shape keys)
		Ref<Model> CreateOwnModel() const;

		// Import
		// `read`: what Reader gave for this file and these settings, taken (the file is not read again)
		static Ref<MeshAsset> Import(const std::filesystem::path& sourcePath, 
									 const MeshImportSettings& settings = MeshImportSettings(),
									 Ref<ModelData> read = nullptr);
		bool Reimport();

	private:
		void CalculateMetadata();
		void SerializeImportSettings(YAML::Emitter& out) const;
		void SerializeMetadata(YAML::Emitter& out) const;
		void DeserializeImportSettings(const YAML::Node& node);
		void DeserializeMetadata(const YAML::Node& node);

	private:
		MeshImportSettings m_ImportSettings;
		MeshMetadata m_Metadata;
		std::filesystem::file_time_type m_SourceLastModified;
		Ref<Model> m_Model;
		Ref<ModelData> m_Prepared;   // read ahead by Preload, taken by the next ReloadModel
	};

}
