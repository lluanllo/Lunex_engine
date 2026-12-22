#pragma once

/**
 * @file Mesh.h
 * @brief GPU mesh resource
 *
 * This is the GPU-ready mesh with vertex/index buffers.
 */

#include "Core/Core.h"
#include "Renderer/Buffer.h"
#include "Renderer/VertexArray.h"
#include "Renderer/Shader.h"
#include "Renderer/Texture.h"

#include <glm/glm.hpp>
#include <vector>
#include <string>

namespace Lunex {

	/**
	 * @struct Vertex
	 * @brief Standard vertex format
	 */
	struct Vertex {
		glm::vec3 Position;
		glm::vec3 Normal;
		glm::vec2 TexCoords;
		glm::vec3 Tangent;
		glm::vec3 Bitangent;
		int EntityID = -1;
		// Second UV set and vertex color (glTF TEXCOORD_1 / COLOR_0). After EntityID: the offsets
		// above are what older shaders and the depth-only passes read
		glm::vec2 TexCoords1{ 0.0f };
		glm::vec4 Color{ 1.0f };
	};

	/**
	 * @struct MeshTexture
	 * @brief Texture reference for mesh rendering
	 */
	struct MeshTexture {
		Ref<Texture2D> Texture;
		std::string Type;
		std::string Path;
	};

	/**
	 * @struct MorphTarget
	 * @brief A shape the mesh was imported with (glTF morph target, FBX blend shape): sparse
	 * offsets from the basis vertices. Shape keys (ShapeKeysComponent) mix them.
	 */
	struct MorphTarget {
		std::string Name;
		float DefaultWeight = 0.0f;
		std::vector<uint32_t> Vertices;            // the vertices it moves
		std::vector<glm::vec3> PositionDeltas;     // per entry of Vertices
		std::vector<glm::vec3> NormalDeltas;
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

		void Draw(const Ref<Shader>& shader);
		// Draw without binding the imported textures (graph materials bind their own)
		void DrawGeometry();
		void SetEntityID(int entityID);

		const std::vector<Vertex>& GetVertices() const { return m_Vertices; }
		const std::vector<uint32_t>& GetIndices() const { return m_Indices; }
		const std::vector<MeshTexture>& GetTextures() const { return m_Textures; }

		Ref<VertexArray> GetVertexArray() const { return m_VertexArray; }

		// Local-space bounding box (computed once at creation)
		const glm::vec3& GetAABBMin() const { return m_AABBMin; }
		const glm::vec3& GetAABBMax() const { return m_AABBMax; }

		// Meshes rewritten every frame (cloth). Vertex / index counts stay the same
		void SetDynamic() { m_Dynamic = true; }
		bool IsDynamic() const { return m_Dynamic; }
		// Never the same for two meshes, even when one takes the memory of another that was freed:
		// what caches of GPU copies are keyed by
		uint64_t GetUniqueID() const { return m_UniqueID; }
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

	private:
		static uint64_t NextUniqueID();

		uint64_t m_UniqueID = NextUniqueID();
		std::vector<Vertex> m_Vertices;
		std::vector<uint32_t> m_Indices;
		std::vector<MeshTexture> m_Textures;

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
		uint64_t m_VertexVersion = 1, m_IndexVersion = 1;

		glm::vec3 m_AABBMin = glm::vec3(0.0f);
		glm::vec3 m_AABBMax = glm::vec3(0.0f);

		// Sampler uniform names ("texture_diffuse1", ...) resolved once instead of every draw
		std::vector<std::string> m_TextureUniformNames;
	};

} // namespace Lunex