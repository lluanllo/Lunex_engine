#pragma once

/**
 * @file Model.h
 * @brief GPU model resource (collection of meshes)
 * 
 * This is the GPU-ready model with multiple meshes.
 */

#include "Mesh.h"
#include "ModelMaterialData.h"
#include "Core/Core.h"
#include "Resources/Animation/Animation.h"

#include <string>
#include <vector>
#include <unordered_map>

#include <glm/glm.hpp>

// Forward declarations
struct aiNode;
struct aiScene;
struct aiMesh;
struct aiMaterial;

namespace Lunex {

	/// How a model file becomes meshes (the import settings of its mesh asset)
	struct ModelImportOptions {
		glm::mat4 Transform{ 1.0f };   // applied to every vertex; skinned meshes get it through the skeleton
		bool FlipUVs = false;
		bool GenerateNormals = true;    // smooth normals for meshes that have none
		bool GenerateTangents = true;   // needed by normal maps
		bool Optimize = true;           // merges meshes and reorders triangles for the vertex cache
	};

	/// A light of the model file (glTF KHR_lights_punctual, FBX, Collada...), in model space
	struct ModelLight {
		enum class Kind { Directional, Point, Spot };
		std::string Name;
		Kind Type = Kind::Point;
		glm::vec3 Color{ 1.0f };
		float Intensity = 1.0f;       // candela (point, spot) or lux (directional), as glTF
		float InnerConeDegrees = 0.0f; // half angles from the axis (spot)
		float OuterConeDegrees = 45.0f;
		glm::vec3 Position{ 0.0f };
		glm::vec3 Direction{ 0.0f, 0.0f, -1.0f };
	};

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
		void Draw(const Ref<Shader>& shader);
		void SetEntityID(int entityID);

		const std::vector<Ref<Mesh>>& GetMeshes() const { return m_Meshes; }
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
		void ProcessNode(aiNode* node, const aiScene* scene, const glm::mat4& parentTransform);
		void BuildSkeleton(const aiScene* scene, const glm::mat4& importTransform);
		Ref<Mesh> ProcessMesh(aiMesh* mesh, const aiScene* scene, const glm::mat4& transform);
		// type: an aiTextureType (an int here: the enum has no fixed type to declare it ahead with)
		std::vector<MeshTexture> LoadMaterialTextures(aiMaterial* mat, int type, const std::string& typeName, const aiScene* scene);
		ModelMaterialData ExtractMaterialData(aiMaterial* material, const aiScene* scene);
		std::string ResolveTexturePath(const std::string& texPath, const aiScene* scene);
		std::string ExtractEmbeddedTexture(int index, const aiScene* scene);

	private:
		std::vector<Ref<Mesh>> m_Meshes;
		std::vector<ModelMaterialData> m_MaterialData;
		std::vector<uint32_t> m_SubmeshMaterialIndices; // Maps each submesh to index in m_MaterialData
		std::string m_Directory;
		std::string m_FileStem;     // file name without extension: names what is extracted from it
		bool m_IsGLTF = false;
		std::vector<MeshTexture> m_TexturesLoaded;

		// Textures decoded in parallel before mesh processing, keyed by the material's texture path
		std::unordered_map<std::string, Ref<Texture2D>> m_PreloadedTextures;
		void PreloadTexturesParallel(const aiScene* scene);

		void LoadAnimations(const aiScene* scene);

		Ref<Skeleton> m_Skeleton;
		bool m_OwnSkeleton = true;   // false: set by SetSkeleton
		std::vector<Ref<AnimationClip>> m_Animations;
		std::vector<ModelLight> m_Lights;
		void LoadLights(const aiScene* scene, const glm::mat4& importTransform);
		
		// Temporary: used during LoadModel to map Assimp material indices to m_MaterialData indices
		std::unordered_map<unsigned int, uint32_t> m_AssimpMatToIndex;
	};

} // namespace Lunex
