#pragma once

/**
 * @file Model.h
 * @brief GPU model resource (collection of meshes)
 * 
 * This is the GPU-ready model with multiple meshes.
 */

#include "Mesh.h"
#include "ModelData.h"
#include "Core/Core.h"
#include "Resources/Animation/Animation.h"

#include <string>
#include <vector>
#include <unordered_map>

#include <glm/glm.hpp>

namespace Lunex {

	/**
	 * @enum ModelType
	 * @brief Type of model source
	 */
	enum class ModelType {
		Cube,
		Sphere,
		Plane,
		Cylinder,
		FromFile
	};

	/**
	 * @class Model
	 * @brief Collection of meshes forming a 3D model
	 */
	class Model {
	public:
		Model() = default;
		Model(const std::string& path, const ModelImportOptions& options = {});
		~Model() = default;

		void LoadModel(const std::string& path, const ModelImportOptions& options = {});
		// A model from data read ahead (LoadModelData of `path`)
		static Ref<Model> CreateFromData(const std::string& path, ModelData&& data);
		// The files of every map of a model that was read from `path` (empty where there is none), and if they are color. Any thread
		static void ImageFiles(const std::string& path, const ModelData& data, std::vector<std::string>& files, std::vector<uint8_t>& colors);
		// Where the active project keeps imported models; empty without a project
		static std::filesystem::path CacheDirectory();
		void Draw(const Ref<Shader>& shader);
		void SetEntityID(int entityID);

		const std::vector<Ref<Mesh>>& GetMeshes() const { return m_Meshes; }
		// The wind moves all of it: what the renderers that go model by model can do
		bool Sways() const {
			for (const Ref<Mesh>& mesh : m_Meshes) if (!mesh->Sways()) return false;
			return !m_Meshes.empty();
		}
		const std::string& GetDirectory() const { return m_Directory; }

		// Skeletal animation (null / empty for static models)
		bool IsSkinned() const { return m_Skeleton != nullptr && m_Skeleton->GetBoneCount() > 0; }
		Ref<Skeleton> GetSkeleton() const { return m_Skeleton; }
		// A skeleton made in the engine (Armature component) for a model imported without one
		void SetSkeleton(Ref<Skeleton> skeleton) { m_Skeleton = std::move(skeleton); m_OwnSkeleton = false; }
		// True when the skeleton came with the file
		bool HasImportedSkeleton() const { return m_Skeleton && m_OwnSkeleton; }
		const std::vector<Ref<AnimationClip>>& GetAnimations() const { return m_Animations; }
		const std::vector<ModelLight>& GetLights() const { return m_Lights; }
		// Per-mesh material data extracted during import
		const std::vector<ModelMaterialData>& GetMaterialData() const { return m_MaterialData; }
		bool HasMaterialData() const { return !m_MaterialData.empty(); }

		// Material index per submesh (maps each mesh to its unique material index in m_MaterialData)
		const std::vector<uint32_t>& GetSubmeshMaterialIndices() const { return m_SubmeshMaterialIndices; }

		// Factory methods for primitives
		static Ref<Model> CreateFromMeshes(std::vector<Ref<Mesh>> meshes) { auto m = CreateRef<Model>(); m->m_Meshes = std::move(meshes); return m; }
		// Generated models (geometry nodes): submesh i uses material slot submeshMaterials[i]
		static Ref<Model> CreateFromMeshes(std::vector<Ref<Mesh>> meshes, std::vector<uint32_t> submeshMaterials) {
			auto m = CreateFromMeshes(std::move(meshes));
			m->m_SubmeshMaterialIndices = std::move(submeshMaterials);
			return m;
		}
		static Ref<Model> CreateCube();
		static Ref<Model> CreateSphere(uint32_t segments = 32);
		static Ref<Model> CreatePlane();
		static Ref<Model> CreateCylinder(uint32_t segments = 32);

	private:
		std::vector<Ref<Mesh>> m_Meshes;
		std::vector<ModelMaterialData> m_MaterialData;
		std::vector<uint32_t> m_SubmeshMaterialIndices; // Maps each submesh to index in m_MaterialData
		std::string m_Directory;

		Ref<Skeleton> m_Skeleton;
		bool m_OwnSkeleton = true;   // false: set by SetSkeleton
		std::vector<Ref<AnimationClip>> m_Animations;
		std::vector<ModelLight> m_Lights;

		// The GPU half of loading: textures and meshes from the data (main thread)
		void Build(const std::string& path, ModelData&& data);
	};

} // namespace Lunex
