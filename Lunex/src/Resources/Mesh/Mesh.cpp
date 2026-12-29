#include "stpch.h"
#include "Mesh.h"

#include "RHI/RHI.h"
#include "Core/JobSystem/JobSystem.h"
#include "Renderer/Lod/MeshLodSource.h"
#include "Renderer/Shadows/ShadowLod.h"
#include "Renderer/Quality.h"

#include <atomic>

namespace Lunex {

	namespace {
		constexpr size_t kMinJobTriangles = 2000;   // smaller ones without their own levels stay whole
		constexpr int kLodUploadsPerFrame = 4;
		int s_LodUploads = 0;
	}

	struct Mesh::LodJob {
		MeshLods Lods;
		std::atomic<bool> Done = false;
	};

	LodView LodView::ForCamera(const glm::mat4& projection, const glm::vec3& eye, float height) {
		const float detail = Quality::Get().Detail;
		return { eye, std::abs(projection[1][1]) * height * 0.5f, detail > 0.0f && height > 0.0f ? 1.0f / detail : 0.0f, projection[3][3] != 0.0f };
	}

	LodView LodView::ForShadow(const glm::vec3& eye, float pixelsPerUnit, bool flat) {
		return { eye, pixelsPerUnit, Quality::Get().Detail > 0.0f ? 1.5f : 0.0f, flat };
	}

	void Mesh::NewFrame() { s_LodUploads = 0; }

	void Mesh::UploadLevels(const Ref<const MeshLods>& lods) {
		m_DrawnLods = lods;
		m_LodArray = VertexArray::Create();
		m_LodArray->AddVertexBuffer(m_VertexBuffer);
		m_LodArray->SetIndexBuffer(IndexBuffer::Create(const_cast<uint32_t*>(lods->Indices.data()), static_cast<uint32_t>(lods->Indices.size())));
	}

	// Whether m_LodArray can be drawn from
	bool Mesh::MakeLevels() {
		if (m_LodArray) return true;
		if (m_Lods) {
			if (m_Lods->Levels.empty()) return false;
			UploadLevels(m_Lods);
			return true;
		}
		if (!m_LodJob) {
			if (m_Indices.size() / 3 < kMinJobTriangles || !JobSystem::IsInitialized()) return false;
			m_LodJob = std::make_shared<LodJob>();
			JobSystem::Get().ScheduleIdle([job = m_LodJob, source = std::make_shared<LodSource>(LodSourceOf(*this))] {
				job->Lods = BuildMeshLods(*source);
				job->Done.store(true, std::memory_order_release);
			});
			return false;
		}
		if (!m_LodJob->Done.load(std::memory_order_acquire) || m_LodJob->Lods.Levels.empty() || s_LodUploads >= kLodUploadsPerFrame) return false;
		s_LodUploads++;
		UploadLevels(Ref<const MeshLods>(m_LodJob, &m_LodJob->Lods));
		m_LodJob->Lods.Indices = {};   // the GPU has them
		return true;
	}

	int Mesh::LevelFor(const glm::mat4& model, const LodView& view) {
		if (!(view.MaxPixels > 0.0f) || m_Skinned || m_Dynamic || !m_VertexArray || !MakeLevels()) return -1;
		float distance = 1.0f;
		if (!view.Flat) {
			glm::vec3 lo, hi;
			TransformAABB(model, m_AABBMin, m_AABBMax, lo, hi);
			distance = glm::length((lo + hi) * 0.5f - view.Eye) - glm::length(hi - lo) * 0.5f;
		}
		return ChooseLod(m_DrawnLods->Levels.data(), static_cast<int>(m_DrawnLods->Levels.size()), ModelScale(model), distance, view.PixelsPerUnit, view.MaxPixels);
	}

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
		DropLevels();
		if (m_VertexBuffer) m_VertexBuffer->SetData(m_Vertices.data(), static_cast<uint32_t>(m_Vertices.size() * sizeof(Vertex)));
	}

	void Mesh::UpdateIndices(std::vector<uint32_t>&& indices) {
		if (indices.size() != m_Indices.size()) return;
		m_Indices = std::move(indices);
		m_IndexVersion++;
		DropLevels();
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

	uint32_t Mesh::DrawGeometry(int level) {
		uint32_t first = 0, count = static_cast<uint32_t>(m_Indices.size());
		if (level >= 0 && m_LodArray) {
			const MeshLods::Level& l = m_DrawnLods->Levels[level];
			first = l.First;
			count = l.Count;
			m_LodArray->Bind();
		}
		else m_VertexArray->Bind();
		if (auto* cmdList = RHI::GetImmediateCommandList())
			cmdList->DrawIndexed(count, 1, first);
		return count;
	}

	uint32_t Mesh::Draw(const Ref<Shader>& shader, int level) {
		for (uint32_t i = 0; i < m_Textures.size(); i++) {
			if (shader) shader->SetInt(m_TextureUniformNames[i], i);
			m_Textures[i].Texture->Bind(i);
		}
		return DrawGeometry(level);
	}

} // namespace Lunex