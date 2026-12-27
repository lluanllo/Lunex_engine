#include "stpch.h"
#include "Model.h"

#include "Log/Log.h"
#include "TextureReference.h"
#include "Project/Project.h"
#include "Renderer/Textures/TextureLibrary.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <unordered_map>

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

namespace Lunex {

	Model::Model(const std::string& path, const ModelImportOptions& options)
	{
		LoadModel(path, options);
	}

	std::filesystem::path Model::CacheDirectory()
	{
		if (!Project::GetActive()) return {};
		return Project::GetActiveProjectDirectory() / "Cache" / "Models";
	}

	void Model::LoadModel(const std::string& path, const ModelImportOptions& options)
	{
		ModelData data;
		const std::filesystem::path cache = CacheDirectory();
		if (!LoadModelData(path, options, cache, cache.empty() ? std::filesystem::path() : Project::GetActiveProjectDirectory(), data)) return;
		Build(path, std::move(data));
	}

	Ref<Model> Model::CreateFromData(const std::string& path, ModelData&& data)
	{
		Ref<Model> model = CreateRef<Model>();
		model->Build(path, std::move(data));
		return model;
	}

	static std::string PreloadKey(const std::string& reference, bool color) {
		return color ? reference + "|srgb" : reference;
	}

	// Where the image a reference names is; empty for an embedded one that could not be written
	static std::string ImageFile(const ModelData& data, const std::string& directory, const std::string& reference) {
		if (!reference.empty() && reference[0] == '*') {
			auto written = data.Embedded.find(reference);
			return written == data.Embedded.end() ? std::string() : (std::filesystem::path(directory) / written->second).generic_string();
		}
		const std::string found = TextureReference::Find(directory, reference);
		// The constructed path even if nothing is there
		return !found.empty() ? found : directory + "/" + reference;
	}

	void Model::ImageFiles(const std::string& path, const ModelData& data, std::vector<std::string>& files, std::vector<uint8_t>& colors) {
		const std::string directory = ModelDirectory(path);
		for (const ModelImage& image : data.Images) {
			files.push_back(ImageFile(data, directory, image.Reference));
			colors.push_back(image.Color ? 1 : 0);
		}
	}

	void Model::Build(const std::string& path, ModelData&& data)
	{
		m_Directory = ModelDirectory(path);
		const std::string& directory = m_Directory;
		auto resolve = [&](const std::string& reference) { return ImageFile(data, directory, reference); };

		// Every map of the model in one go: the library prepares the files in parallel and shares
		// them with the materials made from this model
		std::vector<std::string> paths;
		std::vector<uint8_t> colors;
		ImageFiles(path, data, paths, colors);
		const std::vector<Ref<Texture2D>> textures = TextureLibrary::Load(paths, colors);
		std::unordered_map<std::string, Ref<Texture2D>> preloaded;
		for (size_t i = 0; i < data.Images.size(); i++)
			preloaded[PreloadKey(data.Images[i].Reference, data.Images[i].Color)] = textures[i];

		for (ModelMaterialData& material : data.Materials) {
			ModelTexture* maps[] = { &material.BaseColorTexture, &material.MetallicRoughnessTexture, &material.MetallicTexture,
				&material.RoughnessTexture, &material.NormalTexture, &material.OcclusionTexture, &material.EmissiveTexture,
				&material.SpecularTexture, &material.SpecularColorTexture, &material.TransmissionTexture, &material.ClearcoatTexture,
				&material.ClearcoatRoughnessTexture, &material.ClearcoatNormalTexture, &material.SheenColorTexture,
				&material.SheenRoughnessTexture, &material.AnisotropyTexture };
			for (ModelTexture* map : maps)
				if (map->IsSet()) map->Path = resolve(map->Path);
		}

		static constexpr const char* kSlots[] = { "texture_diffuse", "texture_normal", "texture_metallic", "texture_roughness", "texture_ao", "texture_emissive" };
		std::vector<MeshTexture> loaded;   // one per reference: a map used twice keeps its first slot
		for (ModelMeshData& mesh : data.Meshes) {
			std::vector<MeshTexture> meshTextures;
			const std::vector<ModelMapUse> none;
			const std::vector<ModelMapUse>& uses = mesh.Material < data.Maps.size() ? data.Maps[mesh.Material] : none;
			int slot = -1, choice = 0;
			size_t before = 0;
			for (const ModelMapUse& use : uses) {
				if (use.Slot >= std::size(kSlots)) continue;
				if (use.Slot != slot) { slot = use.Slot; choice = use.Choice; before = meshTextures.size(); }
				else if (use.Choice != choice) {
					if (meshTextures.size() > before) continue;   // an earlier kind of map filled the slot
					choice = use.Choice;
				}

				auto same = std::find_if(loaded.begin(), loaded.end(), [&](const MeshTexture& t) { return std::strcmp(t.Path.c_str(), use.Reference.c_str()) == 0; });
				if (same != loaded.end()) { meshTextures.push_back(*same); continue; }

				const std::string texturePath = resolve(use.Reference);
				if (texturePath.empty()) {
					LNX_LOG_WARN("Could not resolve texture path: {0}", use.Reference);
					continue;
				}
				MeshTexture texture;
				auto ready = preloaded.find(PreloadKey(use.Reference, use.Color));
				texture.Texture = ready != preloaded.end() ? ready->second : TextureLibrary::Load(texturePath, use.Color);
				texture.Type = kSlots[use.Slot];
				texture.Path = use.Reference;
				if (texture.Texture && texture.Texture->IsLoaded()) {
					meshTextures.push_back(texture);
					loaded.push_back(texture);
					LNX_LOG_TRACE("Loaded texture [{0}]: {1}", texture.Type, texturePath);
				}
				else {
					LNX_LOG_WARN("Failed to load texture: {0}", texturePath);
				}
			}

			Ref<Mesh> result = CreateRef<Mesh>(mesh.Vertices, mesh.Indices, meshTextures);
			if (!mesh.MorphTargets.empty()) result->SetMorphTargets(std::move(mesh.MorphTargets));
			if (!mesh.BoneIDs.empty()) result->SetBoneData(mesh.BoneIDs, mesh.BoneWeights, mesh.BoneIDs2, mesh.BoneWeights2);
			m_Meshes.push_back(result);
			m_SubmeshMaterialIndices.push_back(mesh.Material);
			mesh = {};   // the Mesh has its own copy
		}

		m_MaterialData = std::move(data.Materials);
		m_Skeleton = std::move(data.Rig);
		m_Animations = std::move(data.Animations);
		m_Lights = std::move(data.Lights);

		if (IsSkinned()) {
			LNX_LOG_TRACE("Model is skinned: {0} bones, {1} animation(s)", m_Skeleton->GetBoneCount(), m_Animations.size());
		}
		LNX_LOG_TRACE("Model loaded successfully: {0}, Meshes: {1}, Unique Materials: {2}", path, m_Meshes.size(), m_MaterialData.size());
	}

	void Model::Draw(const Ref<Shader>& shader)
	{
		for (auto& mesh : m_Meshes)
			mesh->Draw(shader);
	}

	// ============================================================================
	// PRIMITIVE GENERATORS
	// ============================================================================

	Ref<Model> Model::CreateCube()
	{
		Ref<Model> model = CreateRef<Model>();

		std::vector<Vertex> vertices;
		std::vector<uint32_t> indices;

		// Front face
		vertices.push_back({ {-0.5f, -0.5f,  0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f} });
		vertices.push_back({ { 0.5f, -0.5f,  0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f} });
		vertices.push_back({ { 0.5f,  0.5f,  0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f} });
		vertices.push_back({ {-0.5f,  0.5f,  0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f} });

		// Back face
		vertices.push_back({ { 0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f} });
		vertices.push_back({ {-0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f} });
		vertices.push_back({ {-0.5f,  0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f} });
		vertices.push_back({ { 0.5f,  0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f} });

		// Top face
		vertices.push_back({ {-0.5f,  0.5f,  0.5f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f} });
		vertices.push_back({ { 0.5f,  0.5f,  0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f} });
		vertices.push_back({ { 0.5f,  0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f} });
		vertices.push_back({ {-0.5f,  0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f} });

		// Bottom face
		vertices.push_back({ {-0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f} });
		vertices.push_back({ { 0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f} });
		vertices.push_back({ { 0.5f, -0.5f,  0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f} });
		vertices.push_back({ {-0.5f, -0.5f,  0.5f}, {0.0f, -1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f} });

		// Right face
		vertices.push_back({ { 0.5f, -0.5f,  0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f} });
		vertices.push_back({ { 0.5f, -0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f} });
		vertices.push_back({ { 0.5f,  0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f} });
		vertices.push_back({ { 0.5f,  0.5f,  0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f} });

		// Left face
		vertices.push_back({ {-0.5f, -0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f} });
		vertices.push_back({ {-0.5f, -0.5f,  0.5f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f} });
		vertices.push_back({ {-0.5f,  0.5f,  0.5f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f} });
		vertices.push_back({ {-0.5f,  0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f} });

		// Indices
		for (uint32_t i = 0; i < 6; i++)
		{
			uint32_t offset = i * 4;
			indices.push_back(offset + 0);
			indices.push_back(offset + 1);
			indices.push_back(offset + 2);
			indices.push_back(offset + 2);
			indices.push_back(offset + 3);
			indices.push_back(offset + 0);
		}

		model->m_Meshes.push_back(CreateRef<Mesh>(vertices, indices, std::vector<MeshTexture>()));
		return model;
	}

	Ref<Model> Model::CreateSphere(uint32_t segments)
	{
		Ref<Model> model = CreateRef<Model>();

		std::vector<Vertex> vertices;
		std::vector<uint32_t> indices;

		const float radius = 0.5f;
		const uint32_t rings = segments;
		const uint32_t sectors = segments;

		float const R = 1.0f / (float)(rings - 1);
		float const S = 1.0f / (float)(sectors - 1);

		for (uint32_t r = 0; r < rings; r++)
		{
			for (uint32_t s = 0; s < sectors; s++)
			{
				float const y = sin(-glm::half_pi<float>() + glm::pi<float>() * r * R);
				float const x = cos(2 * glm::pi<float>() * s * S) * sin(glm::pi<float>() * r * R);
				float const z = sin(2 * glm::pi<float>() * s * S) * sin(glm::pi<float>() * r * R);

				Vertex vertex;
				vertex.Position = glm::vec3(x * radius, y * radius, z * radius);
				vertex.Normal = glm::normalize(glm::vec3(x, y, z));
				vertex.TexCoords = glm::vec2(s * S, r * R);

				// Calculate tangent and bitangent for sphere
				float const theta = 2 * glm::pi<float>() * s * S;
				vertex.Tangent = glm::normalize(glm::vec3(-sin(theta), 0.0f, cos(theta)));
				vertex.Bitangent = glm::normalize(glm::cross(vertex.Tangent, vertex.Normal));   // towards +V

				vertices.push_back(vertex);
			}
		}

		for (uint32_t r = 0; r < rings - 1; r++)
		{
			for (uint32_t s = 0; s < sectors - 1; s++)
			{
				// Counter-clockwise from outside
				indices.push_back(r * sectors + s);
				indices.push_back((r + 1) * sectors + (s + 1));
				indices.push_back(r * sectors + (s + 1));

				indices.push_back(r * sectors + s);
				indices.push_back((r + 1) * sectors + s);
				indices.push_back((r + 1) * sectors + (s + 1));
			}
		}

		model->m_Meshes.push_back(CreateRef<Mesh>(vertices, indices, std::vector<MeshTexture>()));
		return model;
	}

	Ref<Model> Model::CreatePlane()
	{
		Ref<Model> model = CreateRef<Model>();

		std::vector<Vertex> vertices;
		std::vector<uint32_t> indices;

		// Plane vertices (Y-up) with proper tangents
		vertices.push_back({ {-0.5f, 0.0f,  0.5f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f} });
		vertices.push_back({ { 0.5f, 0.0f,  0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f} });
		vertices.push_back({ { 0.5f, 0.0f, -0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f} });
		vertices.push_back({ {-0.5f, 0.0f, -0.5f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f} });

		// Indices
		indices = { 0, 1, 2, 2, 3, 0 };

		model->m_Meshes.push_back(CreateRef<Mesh>(vertices, indices, std::vector<MeshTexture>()));
		return model;
	}

	Ref<Model> Model::CreateCylinder(uint32_t segments)
	{
		Ref<Model> model = CreateRef<Model>();

		std::vector<Vertex> vertices;
		std::vector<uint32_t> indices;

		const float radius = 0.5f;
		const float height = 1.0f;
		const float halfHeight = height * 0.5f;

		// Top and bottom circles
		for (uint32_t i = 0; i <= segments; i++)
		{
			float angle = (float)i / (float)segments * glm::two_pi<float>();
			float x = cos(angle) * radius;
			float z = sin(angle) * radius;

			glm::vec3 normal = glm::normalize(glm::vec3(x, 0.0f, z));
			glm::vec3 tangent = glm::normalize(glm::vec3(-sin(angle), 0.0f, cos(angle)));
			glm::vec3 bitangent = glm::vec3(0.0f, 1.0f, 0.0f);

			// Top vertex
			vertices.push_back({ {x, halfHeight, z}, normal, {(float)i / segments, 1.0f}, tangent, bitangent });
			// Bottom vertex
			vertices.push_back({ {x, -halfHeight, z}, normal, {(float)i / segments, 0.0f}, tangent, bitangent });
		}

		// Side faces
		for (uint32_t i = 0; i < segments; i++)
		{
			uint32_t topCurrent = i * 2;
			uint32_t bottomCurrent = i * 2 + 1;
			uint32_t topNext = (i + 1) * 2;
			uint32_t bottomNext = (i + 1) * 2 + 1;

			// Counter-clockwise from outside
			indices.push_back(topCurrent);
			indices.push_back(topNext);
			indices.push_back(bottomCurrent);

			indices.push_back(topNext);
			indices.push_back(bottomNext);
			indices.push_back(bottomCurrent);
		}

		// The caps, with their texture laid flat (as wide as the cylinder)
		for (float side : { 1.0f, -1.0f })
		{
			const uint32_t center = static_cast<uint32_t>(vertices.size());
			const glm::vec3 normal(0.0f, side, 0.0f), tangent(1.0f, 0.0f, 0.0f), bitangent(0.0f, 0.0f, -side);
			vertices.push_back({ {0.0f, side * halfHeight, 0.0f}, normal, {0.5f, 0.5f}, tangent, bitangent });
			for (uint32_t i = 0; i <= segments; i++)
			{
				const float angle = (float)i / (float)segments * glm::two_pi<float>();
				const float x = cos(angle) * radius, z = sin(angle) * radius;
				vertices.push_back({ {x, side * halfHeight, z}, normal, {0.5f + x, 0.5f - z * side}, tangent, bitangent });
			}
			for (uint32_t i = 0; i < segments; i++)
			{
				const uint32_t current = center + 1 + i, next = current + 1;
				indices.push_back(center);
				indices.push_back(side > 0.0f ? next : current);
				indices.push_back(side > 0.0f ? current : next);
			}
		}

		model->m_Meshes.push_back(CreateRef<Mesh>(vertices, indices, std::vector<MeshTexture>()));
		return model;
	}

	void Model::SetEntityID(int entityID) {
		for (auto& mesh : m_Meshes) {
			mesh->SetEntityID(entityID);
		}
	}
}
