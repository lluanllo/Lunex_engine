#pragma once

/**
 * @file Mesh.h
 * @brief GPU mesh resource
 *
 * This is the GPU-ready mesh with vertex/index buffers.
 */

#include "Core/Core.h"
#include "VertexData.h"
#include "Renderer/Buffer.h"
#include "Renderer/VertexArray.h"
#include "Renderer/Shader.h"
#include "Renderer/Texture.h"

#include <glm/glm.hpp>
#include <vector>
#include <string>
#include <memory>

namespace Lunex {

	/**
	 * @struct MeshTexture
	 * @brief Texture reference for mesh rendering
	 */
	struct MeshTexture {
		Ref<Texture2D> Texture;
		std::string Type;
		std::string Path;
	};

	struct MeshLods;
	struct Foliage;

	// OpenGL: what a level of detail is chosen for. MaxPixels: the error it may show (0: whole meshes)
	struct LodView {
		glm::vec3 Eye{ 0.0f };
		float PixelsPerUnit = 0.0f, MaxPixels = 0.0f;   // pixels of a unit at distance 1
		bool Flat = false;                              // parallel rays: the same at any distance
		float Foliage = 1.0f;                           // times MaxPixels, for its voxels
		// A camera of a view `height` pixels high
		static LodView ForCamera(const glm::mat4& projection, const glm::vec3& eye, float height);
		// A shadow map, `pixelsPerUnit` in its texels
		static LodView ForShadow(const glm::vec3& eye, float pixelsPerUnit, bool flat);
	};

	/**
	 * @class Mesh
	 * @brief GPU-ready mesh with vertex/index buffers
	 */
	class Mesh {
	public:
		Mesh(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices,
			const std::vector<MeshTexture>& textures = {});
		~Mesh() = default;

		// Both return the indices drawn. level: of LevelFor, -1 the whole mesh
		uint32_t Draw(const Ref<Shader>& shader, int level = -1);
		// Draw without binding the imported textures (graph materials bind their own)
		uint32_t DrawGeometry(int level = -1);
		// OpenGL: the level `view` may draw, -1 the whole mesh (skinned and dynamic ones always). Levels are made on the
		// first ask: those of SetLods at once, else on an idle job, the whole mesh being drawn meanwhile
		int LevelFor(const glm::mat4& model, const LodView& view);
		// Those the jobs made are uploaded a few per frame
		static void NewFrame();
		void SetEntityID(int entityID);

		const std::vector<Vertex>& GetVertices() const { return m_Vertices; }
		const std::vector<uint32_t>& GetIndices() const { return m_Indices; }
		const std::vector<MeshTexture>& GetTextures() const { return m_Textures; }

		Ref<VertexArray> GetVertexArray() const { return m_VertexArray; }

		// Local-space bounding box (computed once at creation)
		const glm::vec3& GetAABBMin() const { return m_AABBMin; }
		const glm::vec3& GetAABBMax() const { return m_AABBMax; }

		// Levels of detail that whoever made it gives (trees: Nature), in place of those that come from simplifying it. Their
		// triangles use its vertices, which may have some only for them. Before it is drawn for the first time
		void SetLods(Ref<const MeshLods> lods) { m_Lods = std::move(lods); }
		const Ref<const MeshLods>& GetLods() const { return m_Lods; }

		// Loose leaves, needles, blades: from far they are drawn as voxels (Renderer/Lod/MeshVoxels.h). Before it is drawn for the first time
		void SetFoliage(Ref<const Foliage> foliage) { m_Foliage = std::move(foliage); }
		const Foliage* GetFoliage() const { return m_Foliage.get(); }

		// Its colors say how the wind moves it (Nature/Builder.h)
		void SetSways() { m_Sways = true; }
		bool Sways() const { return m_Sways; }

		// Strands of hair: thousands of thin triangles that are not worth cutting for the rays
		void SetStrands() { m_Strands = true; }
		bool IsStrands() const { return m_Strands; }

		// Meshes rewritten every frame (cloth). Vertex / index counts stay the same
		void SetDynamic() { m_Dynamic = true; }
		bool IsDynamic() const { return m_Dynamic; }
		// Never the same for two meshes, even when one takes the memory of another that was freed:
		// what caches of GPU copies are keyed by
		uint64_t GetUniqueID() const { return m_UniqueID; }
		// Expires with the mesh: a cache lets go of its copies then
		std::weak_ptr<const void> GetLife() const { return m_Life; }
		void UpdateVertices(std::vector<Vertex>&& vertices);
		void UpdateIndices(std::vector<uint32_t>&& indices);
		uint64_t GetVertexVersion() const { return m_VertexVersion; }
		uint64_t GetIndexVersion() const { return m_IndexVersion; }

		// Skinning data: up to 8 influences per vertex (second vertex buffer; influences 0-3 at
		// attribute locations 6 = bone ids / 7 = weights, influences 4-7 at 10 / 11)
		void SetBoneData(const std::vector<glm::ivec4>& boneIDs, const std::vector<glm::vec4>& boneWeights);
		void SetBoneData(const std::vector<glm::ivec4>& boneIDs, const std::vector<glm::vec4>& boneWeights,
			const std::vector<glm::ivec4>& boneIDs2, const std::vector<glm::vec4>& boneWeights2);
		bool IsSkinned() const { return m_Skinned; }
		// CPU copy of the skinning data (backends that upload their own buffers, e.g. Vulkan)
		const std::vector<glm::ivec4>& GetBoneIDs() const { return m_BoneIDs; }
		const std::vector<glm::vec4>& GetBoneWeights() const { return m_BoneWeights; }
		const std::vector<glm::ivec4>& GetBoneIDs2() const { return m_BoneIDs2; }
		const std::vector<glm::vec4>& GetBoneWeights2() const { return m_BoneWeights2; }
		// Influence `slot` (0-7) of a vertex: its bone index, and its weight in `weight`
		int GetInfluence(size_t vertex, int slot, float& weight) const;
		// Bumped whenever the skinning data changes (weight paint): GPU copies upload it again
		uint64_t GetSkinVersion() const { return m_SkinVersion; }

		// Imported shapes (empty for most meshes)
		const std::vector<MorphTarget>& GetMorphTargets() const { return m_MorphTargets; }
		void SetMorphTargets(std::vector<MorphTarget> targets) { m_MorphTargets = std::move(targets); }
		// Shape keys: the vertices as they were before any mix (kept once a mix is shown)
		const std::vector<Vertex>& GetBasisVertices() const { return m_Basis.empty() ? m_Vertices : m_Basis; }
		// Shows a mix of shapes: the mesh becomes dynamic (uploaded when it changes)
		void SetMixedVertices(std::vector<Vertex>&& mixed) {
			if (m_Basis.empty()) m_Basis = m_Vertices;
			if (!m_Dynamic) SetDynamic();
			UpdateVertices(std::move(mixed));
		}

		// Transforms a local AABB by a matrix, returning the enclosing world AABB (Arvo's method)
		static void TransformAABB(const glm::mat4& m, const glm::vec3& localMin, const glm::vec3& localMax,
			glm::vec3& outMin, glm::vec3& outMax);

	private:
		void SetupMesh();
		bool MakeLevels();
		void UploadLevels(const Ref<const MeshLods>& lods);
		void DropLevels() { m_LodArray.reset(); m_DrawnLods.reset(); m_LodJob.reset(); m_Voxels.reset(); }
		// OpenGL: the level of its voxels for that error, if it has fewer than `most` triangles and it is there. -1: none
		int VoxelLevelFor(float scale, float distance, float pixelsPerUnit, float maxPixels, size_t most);

	private:
		static uint64_t NextUniqueID();

		uint64_t m_UniqueID = NextUniqueID();
		std::shared_ptr<const void> m_Life = std::make_shared<char>();
		std::vector<Vertex> m_Vertices;
		std::vector<uint32_t> m_Indices;
		std::vector<MeshTexture> m_Textures;
		Ref<const MeshLods> m_Lods;
		Ref<const Foliage> m_Foliage;

		// OpenGL: the same vertices with the indices of the levels
		struct LodJob;
		std::shared_ptr<LodJob> m_LodJob;
		struct VoxelSet;
		std::shared_ptr<VoxelSet> m_Voxels;   // foliage: made by a job, its levels when something draws them
		Ref<const MeshLods> m_DrawnLods;
		Ref<VertexArray> m_LodArray;

		Ref<VertexArray> m_VertexArray;
		Ref<VertexBuffer> m_VertexBuffer;
		Ref<IndexBuffer> m_IndexBuffer;

		Ref<VertexBuffer> m_BoneBuffer;
		std::vector<MorphTarget> m_MorphTargets;
		std::vector<Vertex> m_Basis;
		std::vector<glm::ivec4> m_BoneIDs;
		std::vector<glm::vec4> m_BoneWeights;
		std::vector<glm::ivec4> m_BoneIDs2;
		std::vector<glm::vec4> m_BoneWeights2;
		uint64_t m_SkinVersion = 0;
		bool m_Skinned = false;
		bool m_Dynamic = false;
		bool m_Sways = false;
		bool m_Strands = false;
		uint64_t m_VertexVersion = 1, m_IndexVersion = 1;

		glm::vec3 m_AABBMin = glm::vec3(0.0f);
		glm::vec3 m_AABBMax = glm::vec3(0.0f);

		// Sampler uniform names ("texture_diffuse1", ...) resolved once instead of every draw
		std::vector<std::string> m_TextureUniformNames;
	};

} // namespace Lunex