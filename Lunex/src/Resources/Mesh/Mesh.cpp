#include "stpch.h"
#include "Mesh.h"

#include "RHI/RHI.h"

#include <atomic>

namespace Lunex {

	uint64_t Mesh::NextUniqueID() {
		static std::atomic<uint64_t> next{ 1 };
		return next.fetch_add(1, std::memory_order_relaxed);
	}

	Mesh::Mesh(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices, const std::vector<MeshTexture>& textures)
		: m_Vertices(vertices), m_Indices(indices), m_Textures(textures)
	{
		SetupMesh();
	}

	void Mesh::SetupMesh() {
		// Bounding box
		if (!m_Vertices.empty()) {
			m_AABBMin = m_AABBMax = m_Vertices[0].Position;
			for (const auto& v : m_Vertices) {
				m_AABBMin = glm::min(m_AABBMin, v.Position);
				m_AABBMax = glm::max(m_AABBMax, v.Position);
			}
		}

		// Sampler uniform names
		uint32_t diffuseNr = 1, specularNr = 1, normalNr = 1, heightNr = 1;
		m_TextureUniformNames.reserve(m_Textures.size());
		for (const auto& tex : m_Textures) {
			std::string number;
			if (tex.Type == "texture_diffuse")       number = std::to_string(diffuseNr++);
			else if (tex.Type == "texture_specular") number = std::to_string(specularNr++);
			else if (tex.Type == "texture_normal")   number = std::to_string(normalNr++);
			else if (tex.Type == "texture_height")   number = std::to_string(heightNr++);
			m_TextureUniformNames.push_back(tex.Type + number);
		}

		m_VertexArray = VertexArray::Create();

		m_VertexBuffer = VertexBuffer::Create((float*)m_Vertices.data(), (uint32_t)(m_Vertices.size() * sizeof(Vertex)));

		BufferLayout layout = {
			{ ShaderDataType::Float3, "a_Position" },
			{ ShaderDataType::Float3, "a_Normal" },
			{ ShaderDataType::Float2, "a_TexCoords" },
			{ ShaderDataType::Float3, "a_Tangent" },
			{ ShaderDataType::Float3, "a_Bitangent" },
			{ ShaderDataType::Int,    "a_EntityID" },
			// Locations 6 and 7 are the bones (SetBoneData)
			BufferElement(ShaderDataType::Float2, "a_TexCoords1").At(8),
			{ ShaderDataType::Float4, "a_Color" }
		};

		m_VertexBuffer->SetLayout(layout);
		m_VertexArray->AddVertexBuffer(m_VertexBuffer);

		m_IndexBuffer = IndexBuffer::Create(m_Indices.data(), (uint32_t)m_Indices.size());
		m_VertexArray->SetIndexBuffer(m_IndexBuffer);
	}

	void Mesh::SetBoneData(const std::vector<glm::ivec4>& boneIDs, const std::vector<glm::vec4>& boneWeights) {
		SetBoneData(boneIDs, boneWeights, std::vector<glm::ivec4>(boneIDs.size(), glm::ivec4(0)), std::vector<glm::vec4>(boneWeights.size(), glm::vec4(0.0f)));
	}

	void Mesh::SetBoneData(const std::vector<glm::ivec4>& boneIDs, const std::vector<glm::vec4>& boneWeights,
		const std::vector<glm::ivec4>& boneIDs2, const std::vector<glm::vec4>& boneWeights2) {
		const size_t n = m_Vertices.size();
		if (boneIDs.size() != n || boneWeights.size() != n || boneIDs2.size() != n || boneWeights2.size() != n) return;
		m_BoneIDs = boneIDs;
		m_BoneWeights = boneWeights;
		m_BoneIDs2 = boneIDs2;
		m_BoneWeights2 = boneWeights2;
		m_SkinVersion++;

		// OpenGL: one bone buffer, influences 0-3 at locations 6 / 7 and 4-7 at 10 / 11
		struct BoneVertex { glm::ivec4 IDs; glm::vec4 Weights; glm::ivec4 IDs2; glm::vec4 Weights2; };
		std::vector<BoneVertex> data(n);
		for (size_t i = 0; i < n; i++) data[i] = { boneIDs[i], boneWeights[i], boneIDs2[i], boneWeights2[i] };
		if (!m_VertexArray) { m_Skinned = true; return; }
		if (m_BoneBuffer) {   // new weights (weight paint): same layout, new contents
			m_BoneBuffer->SetData(data.data(), static_cast<uint32_t>(data.size() * sizeof(BoneVertex)));
			m_Skinned = true;
			return;
		}
		m_BoneBuffer = VertexBuffer::Create(reinterpret_cast<float*>(data.data()),
			static_cast<uint32_t>(data.size() * sizeof(BoneVertex)));
		m_BoneBuffer->SetLayout({
			BufferElement(ShaderDataType::Int4, "a_BoneIDs").At(6),
			{ ShaderDataType::Float4, "a_BoneWeights" },
			BufferElement(ShaderDataType::Int4, "a_BoneIDs2").At(10),
			{ ShaderDataType::Float4, "a_BoneWeights2" }
		});
		m_VertexArray->AddVertexBuffer(m_BoneBuffer);
		m_Skinned = true;
	}

	int Mesh::GetInfluence(size_t vertex, int slot, float& weight) const {
		if (slot < 4) { weight = m_BoneWeights[vertex][slot]; return m_BoneIDs[vertex][slot]; }
		weight = m_BoneWeights2[vertex][slot - 4];
		return m_BoneIDs2[vertex][slot - 4];
	}

	void Mesh::UpdateVertices(std::vector<Vertex>&& vertices) {
		if (vertices.size() != m_Vertices.size() || vertices.empty()) return;
		m_Vertices = std::move(vertices);
		m_AABBMin = m_AABBMax = m_Vertices[0].Position;
		for (const auto& v : m_Vertices) {
			m_AABBMin = glm::min(m_AABBMin, v.Position);
			m_AABBMax = glm::max(m_AABBMax, v.Position);
		}
		m_VertexVersion++;
		if (m_VertexBuffer) m_VertexBuffer->SetData(m_Vertices.data(), static_cast<uint32_t>(m_Vertices.size() * sizeof(Vertex)));
	}

	void Mesh::UpdateIndices(std::vector<uint32_t>&& indices) {
		if (indices.size() != m_Indices.size()) return;
		m_Indices = std::move(indices);
		m_IndexVersion++;
		m_IndexBuffer = IndexBuffer::Create(m_Indices.data(), static_cast<uint32_t>(m_Indices.size()));
		m_VertexArray->SetIndexBuffer(m_IndexBuffer);
	}

	void Mesh::SetEntityID(int entityID) {
		for (auto& vertex : m_Vertices) {
			vertex.EntityID = entityID;
		}

		m_VertexBuffer->SetData(m_Vertices.data(),
			(uint32_t)(m_Vertices.size() * sizeof(Vertex)));
	}

	void Mesh::TransformAABB(const glm::mat4& m, const glm::vec3& localMin, const glm::vec3& localMax,
		glm::vec3& outMin, glm::vec3& outMax) {
		glm::vec3 center = (localMin + localMax) * 0.5f;
		glm::vec3 extents = (localMax - localMin) * 0.5f;
		glm::vec3 worldCenter = glm::vec3(m * glm::vec4(center, 1.0f));
		glm::vec3 worldExtents(
			std::abs(m[0][0]) * extents.x + std::abs(m[1][0]) * extents.y + std::abs(m[2][0]) * extents.z,
			std::abs(m[0][1]) * extents.x + std::abs(m[1][1]) * extents.y + std::abs(m[2][1]) * extents.z,
			std::abs(m[0][2]) * extents.x + std::abs(m[1][2]) * extents.y + std::abs(m[2][2]) * extents.z);
		outMin = worldCenter - worldExtents;
		outMax = worldCenter + worldExtents;
	}

	void Mesh::DrawGeometry() {
		m_VertexArray->Bind();
		if (auto* cmdList = RHI::GetImmediateCommandList())
			cmdList->DrawIndexed((uint32_t)m_Indices.size());
	}

	void Mesh::Draw(const Ref<Shader>& shader) {
		for (uint32_t i = 0; i < m_Textures.size(); i++) {
			if (shader) shader->SetInt(m_TextureUniformNames[i], i);
			m_Textures[i].Texture->Bind(i);
		}

		m_VertexArray->Bind();
		auto* cmdList = RHI::GetImmediateCommandList();
		if (cmdList) {
			cmdList->DrawIndexed((uint32_t)m_Indices.size());
		}
	}

} // namespace Lunex