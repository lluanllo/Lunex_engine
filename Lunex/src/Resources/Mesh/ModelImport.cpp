#include "stpch.h"
#include "ModelData.h"
#include "VertexWeld.h"
#include "ModelCache.h"
#include "AssimpMaterialReader.h"

#include "Log/Log.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>
#include <unordered_set>

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <assimp/GltfMaterial.h>
#include <assimp/version.h>

#include <glm/glm.hpp>

#include "stb_image_write.h"

namespace Lunex {

	// Helper to convert aiMatrix4x4 to glm::mat4
	static glm::mat4 AiMatrix4x4ToGlm(const aiMatrix4x4& from) {
		glm::mat4 to;
		to[0][0] = from.a1; to[1][0] = from.a2; to[2][0] = from.a3; to[3][0] = from.a4;
		to[0][1] = from.b1; to[1][1] = from.b2; to[2][1] = from.b3; to[3][1] = from.b4;
		to[0][2] = from.c1; to[1][2] = from.c2; to[2][2] = from.c3; to[3][2] = from.c4;
		to[0][3] = from.d1; to[1][3] = from.d2; to[2][3] = from.d3; to[3][3] = from.d4;
		return to;
	}

	static glm::mat4 ToGlm(const aiMatrix4x4& m) {
		// assimp is row-major, glm is column-major
		return glm::mat4(
			m.a1, m.b1, m.c1, m.d1,
			m.a2, m.b2, m.c2, m.d2,
			m.a3, m.b3, m.c3, m.d3,
			m.a4, m.b4, m.c4, m.d4);
	}

	static void BuildSkeleton(ModelData& data, const aiScene* scene, const glm::mat4& importTransform)
	{
		bool hasBones = false;
		for (uint32_t i = 0; i < scene->mNumMeshes && !hasBones; i++)
			hasBones = scene->mMeshes[i]->HasBones();
		if (!hasBones) return;

		data.Rig = CreateRef<Skeleton>();

		// Bone palette: every bone referenced by any mesh
		for (uint32_t i = 0; i < scene->mNumMeshes; i++) {
			const aiMesh* mesh = scene->mMeshes[i];
			for (uint32_t b = 0; b < mesh->mNumBones; b++) {
				const aiBone* bone = mesh->mBones[b];
				data.Rig->AddBone(bone->mName.C_Str(), ToGlm(bone->mOffsetMatrix));
			}
		}

		// Node hierarchy, parents first
		std::function<void(const aiNode*, int)> addNode = [&](const aiNode* node, int parent) {
			SkeletonNode sn;
			sn.Name = node->mName.C_Str();
			sn.Parent = parent;
			sn.LocalBindTransform = ToGlm(node->mTransformation);
			auto bone = data.Rig->BoneIndexByName.find(sn.Name);
			sn.BoneIndex = (bone != data.Rig->BoneIndexByName.end()) ? bone->second : -1;

			int index = static_cast<int>(data.Rig->Nodes.size());
			data.Rig->NodeIndexByName[sn.Name] = index;
			data.Rig->Nodes.push_back(sn);

			for (uint32_t c = 0; c < node->mNumChildren; c++)
				addNode(node->mChildren[c], index);
		};
		addNode(scene->mRootNode, -1);

		// Skinned vertices stay in bind space: the import transform goes after the skinning
		data.Rig->GlobalInverse = importTransform * glm::inverse(ToGlm(scene->mRootNode->mTransformation));

		if (data.Rig->GetBoneCount() > MAX_BONES) {
			LNX_LOG_WARN("Model has {0} bones (max {1}); extra bones will be ignored",
				data.Rig->GetBoneCount(), MAX_BONES);
		}
	}

	namespace {
		// A morph target's name; FBX names a blend shape "Channel.Shape" (the key's name twice when Blender wrote it)
		std::string MorphName(const aiAnimMesh* anim, uint32_t index) {
			std::string name = anim && anim->mName.length > 0 ? std::string(anim->mName.C_Str()) : "Key " + std::to_string(index + 1);
			if (name.size() % 2 == 1) {
				const size_t half = name.size() / 2;
				if (name[half] == '.' && name.compare(0, half, name, half + 1, half) == 0) name = name.substr(0, half);
			}
			return name;
		}
	}

	static void LoadAnimations(ModelData& data, const aiScene* scene)
	{
		if (!data.Rig) return;

		for (uint32_t a = 0; a < scene->mNumAnimations; a++) {
			const aiAnimation* anim = scene->mAnimations[a];
			auto clip = CreateRef<AnimationClip>();
			clip->Name = anim->mName.length > 0 ? anim->mName.C_Str() : ("Animation " + std::to_string(a));
			clip->DurationTicks = static_cast<float>(anim->mDuration);
			clip->TicksPerSecond = anim->mTicksPerSecond > 0.0 ? static_cast<float>(anim->mTicksPerSecond) : 25.0f;

			for (uint32_t c = 0; c < anim->mNumChannels; c++) {
				const aiNodeAnim* src = anim->mChannels[c];
				auto node = data.Rig->NodeIndexByName.find(src->mNodeName.C_Str());
				if (node == data.Rig->NodeIndexByName.end()) continue;

				AnimationChannel ch;
				ch.NodeIndex = node->second;
				for (uint32_t k = 0; k < src->mNumPositionKeys; k++) {
					const auto& key = src->mPositionKeys[k];
					ch.Positions.push_back({ static_cast<float>(key.mTime), glm::vec3(key.mValue.x, key.mValue.y, key.mValue.z) });
				}
				for (uint32_t k = 0; k < src->mNumRotationKeys; k++) {
					const auto& key = src->mRotationKeys[k];
					ch.Rotations.push_back({ static_cast<float>(key.mTime), glm::quat(key.mValue.w, key.mValue.x, key.mValue.y, key.mValue.z) });
				}
				for (uint32_t k = 0; k < src->mNumScalingKeys; k++) {
					const auto& key = src->mScalingKeys[k];
					ch.Scales.push_back({ static_cast<float>(key.mTime), glm::vec3(key.mValue.x, key.mValue.y, key.mValue.z) });
				}
				clip->Channels.push_back(std::move(ch));
			}

			// Shape keys animated by the clip: each key of a channel gives the weights of some targets
			for (uint32_t c = 0; c < anim->mNumMorphMeshChannels; c++) {
				const aiMeshMorphAnim* src = anim->mMorphMeshChannels[c];
				// The mesh it animates: by name (glTF names the channel after the mesh's node), else the first with shapes
				const aiMesh* target = nullptr;
				std::string channelName = src->mName.C_Str();
				if (const size_t star = channelName.find('*'); star != std::string::npos) channelName = channelName.substr(0, star);
				for (uint32_t m = 0; m < scene->mNumMeshes && !target; m++)
					if (scene->mMeshes[m]->mNumAnimMeshes > 0 && channelName == scene->mMeshes[m]->mName.C_Str()) target = scene->mMeshes[m];
				for (uint32_t m = 0; m < scene->mNumMeshes && !target; m++)
					if (scene->mMeshes[m]->mNumAnimMeshes > 0) target = scene->mMeshes[m];
				if (!target) continue;
				std::vector<MorphChannel> channels(target->mNumAnimMeshes);
				for (uint32_t t = 0; t < target->mNumAnimMeshes; t++) channels[t].Key = MorphName(target->mAnimMeshes[t], t);
				// A key lists the weights that change (FBX): the others keep their last value
				std::vector<float> weights(target->mNumAnimMeshes, 0.0f);
				for (uint32_t k = 0; k < src->mNumKeys; k++) {
					const aiMeshMorphKey& key = src->mKeys[k];
					for (uint32_t j = 0; j < key.mNumValuesAndWeights; j++)
						if (key.mValues[j] < weights.size()) weights[key.mValues[j]] = static_cast<float>(key.mWeights[j]);
					for (uint32_t t = 0; t < weights.size(); t++) channels[t].Values.push_back({ static_cast<float>(key.mTime), weights[t] });
				}
				for (auto& ch : channels) {
					bool exists = false;
					for (const auto& have : clip->Morphs) exists |= have.Key == ch.Key;
					if (!exists && !ch.Values.empty()) clip->Morphs.push_back(std::move(ch));
				}
			}

			data.Animations.push_back(clip);
		}
	}

	static void LoadLights(ModelData& data, const aiScene* scene, const glm::mat4& importTransform)
	{
		for (uint32_t i = 0; i < scene->mNumLights; i++) {
			const aiLight* source = scene->mLights[i];
			ModelLight light;
			switch (source->mType) {
				case aiLightSource_DIRECTIONAL: light.Type = ModelLight::Kind::Directional; break;
				case aiLightSource_POINT: light.Type = ModelLight::Kind::Point; break;
				case aiLightSource_SPOT: light.Type = ModelLight::Kind::Spot; break;
				default: continue;   // ambient and area lights have no match
			}
			light.Name = source->mName.C_Str();
			// The importers give color * intensity
			const glm::vec3 radiance(source->mColorDiffuse.r, source->mColorDiffuse.g, source->mColorDiffuse.b);
			light.Intensity = std::max({ radiance.r, radiance.g, radiance.b });
			light.Color = light.Intensity > 0.0f ? radiance / light.Intensity : glm::vec3(1.0f);
			light.InnerConeDegrees = glm::degrees(source->mAngleInnerCone);
			light.OuterConeDegrees = glm::degrees(source->mAngleOuterCone);

			// The light's node places it; its position and direction are in that node's space
			glm::mat4 transform(1.0f);
			for (const aiNode* node = scene->mRootNode->FindNode(source->mName); node; node = node->mParent)
				transform = AiMatrix4x4ToGlm(node->mTransformation) * transform;
			transform = importTransform * transform;
			light.Position = glm::vec3(transform * glm::vec4(source->mPosition.x, source->mPosition.y, source->mPosition.z, 1.0f));
			const glm::vec3 direction = glm::mat3(transform) * glm::vec3(source->mDirection.x, source->mDirection.y, source->mDirection.z);
			if (glm::length(direction) > 1e-6f) light.Direction = glm::normalize(direction);
			data.Lights.push_back(std::move(light));
		}
	}

	// Written there and renamed: another thread that imports the same model never sees half an image
	static std::filesystem::path Aside(std::filesystem::path path)
	{
		return path += ".tmp" + std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id()));
	}

	// The file written for an embedded texture, from the model's folder; empty if it cannot be written
	static std::string ExtractEmbeddedTexture(const std::string& directory, const std::string& stem, int index, const aiScene* scene)
	{
		if (index < 0 || index >= static_cast<int>(scene->mNumTextures)) return "";
		const aiTexture* texture = scene->mTextures[index];

		// <model>.textures/<image name or index>: models of one folder never share these files
		std::string name = std::filesystem::path(texture->mFilename.C_Str()).stem().string();
		for (char& c : name)
			if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') c = '_';
		if (name.empty()) name = "texture";
		name += "_" + std::to_string(index);
		const std::filesystem::path folder = std::filesystem::path(directory) / (stem + ".textures");
		std::error_code ec;
		std::filesystem::create_directories(folder, ec);

		if (texture->mHeight == 0) {   // compressed (png, jpg...): mWidth bytes of the file
			std::string extension = texture->achFormatHint[0] ? texture->achFormatHint : "png";
			if (extension == "jpeg") extension = "jpg";
			const std::filesystem::path path = folder / (name + "." + extension);
			const size_t bytes = texture->mWidth;
			if (!std::filesystem::exists(path) || std::filesystem::file_size(path, ec) != bytes) {
				const std::filesystem::path aside = Aside(path);
				std::ofstream out(aside, std::ios::binary);
				if (!out) { LNX_LOG_WARN("Could not extract embedded texture [{0}] to {1}", index, path.string()); return ""; }
				out.write(reinterpret_cast<const char*>(texture->pcData), static_cast<std::streamsize>(bytes));
				out.close();
				std::filesystem::rename(aside, path, ec);
				LNX_LOG_INFO("Extracted embedded texture [{0}] -> {1}", index, path.string());
			}
			return stem + ".textures/" + path.filename().generic_string();
		}

		// Raw BGRA texels: saved as PNG
		const std::filesystem::path path = folder / (name + ".png");
		if (!std::filesystem::exists(path)) {
			const uint32_t w = texture->mWidth, h = texture->mHeight;
			std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4);
			for (size_t i = 0; i < static_cast<size_t>(w) * h; i++) {
				const aiTexel& t = texture->pcData[i];
				rgba[i * 4 + 0] = t.r; rgba[i * 4 + 1] = t.g; rgba[i * 4 + 2] = t.b; rgba[i * 4 + 3] = t.a;
			}
			const std::filesystem::path aside = Aside(path);
			const bool written = stbi_write_png(aside.string().c_str(), static_cast<int>(w), static_cast<int>(h), 4, rgba.data(), static_cast<int>(w * 4)) != 0;
			if (written) std::filesystem::rename(aside, path, ec);
			if (!written) {
				LNX_LOG_WARN("Could not write embedded texture [{0}] to {1}", index, path.string());
				return "";
			}
			LNX_LOG_INFO("Extracted embedded texture [{0}] -> {1}", index, path.string());
		}
		return stem + ".textures/" + path.filename().generic_string();
	}

	// A material reference, its embedded texture written out; empty when that fails
	static std::string Reference(ModelData& data, const std::string& directory, const std::string& stem, const std::string& reference, const aiScene* scene)
	{
		// Embedded textures ("*0", "*1"...): written next to the model once, read like any other file
		if (reference.empty() || reference[0] != '*') return reference;
		if (data.Embedded.count(reference)) return reference;
		const std::string written = ExtractEmbeddedTexture(directory, stem, std::atoi(reference.c_str() + 1), scene);
		if (written.empty()) return "";
		data.Embedded[reference] = written;
		return reference;
	}

	// Base color and emission maps hold sRGB colors; the other maps are data
	static bool IsColorTexture(aiTextureType type) {
		return type == aiTextureType_BASE_COLOR || type == aiTextureType_DIFFUSE || type == aiTextureType_EMISSIVE;
	}

	// The maps a mesh of the material draws with: per slot the kinds it takes, in order
	static std::vector<ModelMapUse> ReadMaps(const aiMaterial& material)
	{
		const std::vector<aiTextureType> slots[] = {
			{ aiTextureType_BASE_COLOR, aiTextureType_DIFFUSE },
			{ aiTextureType_NORMALS, aiTextureType_HEIGHT },
			{ aiTextureType_METALNESS },
			{ aiTextureType_DIFFUSE_ROUGHNESS, aiTextureType_SHININESS },
			{ aiTextureType_AMBIENT_OCCLUSION, aiTextureType_LIGHTMAP, aiTextureType_AMBIENT },
			{ aiTextureType_EMISSIVE }
		};
		std::vector<ModelMapUse> maps;
		for (uint8_t slot = 0; slot < std::size(slots); slot++)
			for (uint8_t choice = 0; choice < slots[slot].size(); choice++) {
				const aiTextureType type = slots[slot][choice];
				for (uint32_t i = 0; i < material.GetTextureCount(type); i++) {
					aiString str;
					material.GetTexture(type, i, &str);
					maps.push_back({ slot, choice, IsColorTexture(type), str.C_Str() });
				}
			}
		return maps;
	}

	static ModelMeshData ProcessMesh(const ModelData& data, const aiMesh* mesh, const glm::mat4& transform)
	{
		ModelMeshData result;
		std::vector<Vertex>& vertices = result.Vertices;
		std::vector<uint32_t>& indices = result.Indices;
		result.Material = mesh->mMaterialIndex;

		bool hasUVs = mesh->HasTextureCoords(0);
		LNX_LOG_TRACE("Processing mesh: {0} vertices, Has UVs: {1}, Has Normals: {2}",
			mesh->mNumVertices,
			hasUVs ? "Yes" : "No",
			mesh->HasNormals() ? "Yes" : "No");

		// Normal matrix for transforming normals (inverse transpose of upper-left 3x3)
		glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(transform)));

		// Process vertices
		for (uint32_t i = 0; i < mesh->mNumVertices; i++)
		{
			Vertex vertex;

			// Position - apply node transform
			glm::vec4 pos = transform * glm::vec4(mesh->mVertices[i].x, mesh->mVertices[i].y, mesh->mVertices[i].z, 1.0f);
			vertex.Position = glm::vec3(pos);

			// Normals - apply normal matrix
			if (mesh->HasNormals())
			{
				glm::vec3 normal = glm::vec3(mesh->mNormals[i].x, mesh->mNormals[i].y, mesh->mNormals[i].z);
				vertex.Normal = glm::normalize(normalMatrix * normal);
			}
			else
			{
				vertex.Normal = glm::vec3(0.0f, 1.0f, 0.0f);
			}

			// Texture coordinates
			if (hasUVs)
			{
				float u = mesh->mTextureCoords[0][i].x;
				float v = mesh->mTextureCoords[0][i].y;
				vertex.TexCoords = glm::vec2(u, v);
			}
			else
			{
				vertex.TexCoords = glm::vec2(0.0f, 0.0f);
			}

			// Second UV set (glTF TEXCOORD_1: light maps, occlusion) and vertex colors (COLOR_0, linear)
			if (mesh->HasTextureCoords(1))
				vertex.TexCoords1 = glm::vec2(mesh->mTextureCoords[1][i].x, mesh->mTextureCoords[1][i].y);
			if (mesh->HasVertexColors(0))
			{
				const aiColor4D& c = mesh->mColors[0][i];
				vertex.Color = glm::vec4(c.r, c.g, c.b, c.a);
			}

			// Tangent and Bitangent - apply normal matrix
			if (mesh->HasTangentsAndBitangents())
			{
				glm::vec3 tangent = glm::vec3(mesh->mTangents[i].x, mesh->mTangents[i].y, mesh->mTangents[i].z);
				glm::vec3 bitangent = glm::vec3(mesh->mBitangents[i].x, mesh->mBitangents[i].y, mesh->mBitangents[i].z);
				vertex.Tangent = glm::normalize(normalMatrix * tangent);
				vertex.Bitangent = glm::normalize(normalMatrix * bitangent);
			}
			else
			{
				vertex.Tangent = glm::vec3(1.0f, 0.0f, 0.0f);
				vertex.Bitangent = glm::vec3(0.0f, 0.0f, 1.0f);
			}

			vertices.push_back(vertex);
		}

		// Calculate tangents and bitangents if they weren't provided by Assimp
		if (!mesh->HasTangentsAndBitangents() && hasUVs)
		{
			LNX_LOG_TRACE("Calculating tangents and bitangents manually");

			for (auto& vertex : vertices)
			{
				vertex.Tangent = glm::vec3(0.0f);
				vertex.Bitangent = glm::vec3(0.0f);
			}

			for (uint32_t i = 0; i < mesh->mNumFaces; i++)
			{
				aiFace face = mesh->mFaces[i];
				if (face.mNumIndices == 3)
				{
					uint32_t i0 = face.mIndices[0];
					uint32_t i1 = face.mIndices[1];
					uint32_t i2 = face.mIndices[2];

					glm::vec3& v0 = vertices[i0].Position;
					glm::vec3& v1 = vertices[i1].Position;
					glm::vec3& v2 = vertices[i2].Position;

					glm::vec2& uv0 = vertices[i0].TexCoords;
					glm::vec2& uv1 = vertices[i1].TexCoords;
					glm::vec2& uv2 = vertices[i2].TexCoords;

					glm::vec3 edge1 = v1 - v0;
					glm::vec3 edge2 = v2 - v0;
					glm::vec2 deltaUV1 = uv1 - uv0;
					glm::vec2 deltaUV2 = uv2 - uv0;

					float denominator = deltaUV1.x * deltaUV2.y - deltaUV2.x * deltaUV1.y;
					float f = (abs(denominator) > 0.0001f) ? 1.0f / denominator : 0.0f;

					glm::vec3 tangent;
					tangent.x = f * (deltaUV2.y * edge1.x - deltaUV1.y * edge2.x);
					tangent.y = f * (deltaUV2.y * edge1.y - deltaUV1.y * edge2.y);
					tangent.z = f * (deltaUV2.y * edge1.z - deltaUV1.y * edge2.z);

					glm::vec3 bitangent;
					bitangent.x = f * (-deltaUV2.x * edge1.x + deltaUV1.x * edge2.x);
					bitangent.y = f * (-deltaUV2.x * edge1.y + deltaUV1.x * edge2.y);
					bitangent.z = f * (-deltaUV2.x * edge1.z + deltaUV1.x * edge2.z);

					vertices[i0].Tangent += tangent;
					vertices[i1].Tangent += tangent;
					vertices[i2].Tangent += tangent;

					vertices[i0].Bitangent += bitangent;
					vertices[i1].Bitangent += bitangent;
					vertices[i2].Bitangent += bitangent;
				}
			}

			for (auto& vertex : vertices)
			{
				glm::vec3 n = vertex.Normal;
				glm::vec3 t = vertex.Tangent;

				if (glm::length(t) > 0.0001f) {
					t = glm::normalize(t - n * glm::dot(n, t));

					if (glm::dot(glm::cross(n, t), vertex.Bitangent) < 0.0f)
					{
						t = t * -1.0f;
					}

					vertex.Tangent = t;
					vertex.Bitangent = glm::cross(n, t);
				}
				else {
					vertex.Tangent = glm::vec3(1.0f, 0.0f, 0.0f);
					vertex.Bitangent = glm::vec3(0.0f, 0.0f, 1.0f);
				}
			}
		}

		// Process indices. A mirrored node (negative scale) turns the triangles inside out: reversed back
		const bool mirrored = glm::determinant(glm::mat3(transform)) < 0.0f;
		for (uint32_t i = 0; i < mesh->mNumFaces; i++)
		{
			const aiFace& face = mesh->mFaces[i];
			if (mirrored && face.mNumIndices == 3) {
				indices.insert(indices.end(), { face.mIndices[0], face.mIndices[2], face.mIndices[1] });
				continue;
			}
			for (uint32_t j = 0; j < face.mNumIndices; j++)
				indices.push_back(face.mIndices[j]);
		}

		// Morph targets (glTF) / blend shapes (FBX): offsets from the basis, in the same space
		// as the vertices (the node transform applied)
		if (mesh->mNumAnimMeshes > 0) {
			std::vector<MorphTarget> targets;
			for (uint32_t a = 0; a < mesh->mNumAnimMeshes; a++) {
				const aiAnimMesh* anim = mesh->mAnimMeshes[a];
				if (!anim || !anim->HasPositions() || anim->mNumVertices != mesh->mNumVertices) continue;
				MorphTarget t;
				t.Name = MorphName(anim, a);
				t.DefaultWeight = anim->mWeight;
				for (uint32_t i = 0; i < anim->mNumVertices && i < vertices.size(); i++) {
					const glm::vec3 p = glm::vec3(transform * glm::vec4(anim->mVertices[i].x, anim->mVertices[i].y, anim->mVertices[i].z, 1.0f));
					const glm::vec3 dp = p - vertices[i].Position;
					glm::vec3 dn(0.0f);
					if (anim->HasNormals()) {
						const glm::vec3 n = glm::normalize(normalMatrix * glm::vec3(anim->mNormals[i].x, anim->mNormals[i].y, anim->mNormals[i].z));
						dn = n - vertices[i].Normal;
					}
					if (glm::dot(dp, dp) < 1e-14f && glm::dot(dn, dn) < 1e-10f) continue;
					t.Vertices.push_back(i);
					t.PositionDeltas.push_back(dp);
					t.NormalDeltas.push_back(dn);
				}
				targets.push_back(std::move(t));
			}
			LNX_LOG_INFO("Mesh has {0} shape keys", targets.size());
			result.MorphTargets = std::move(targets);
		}

		// Skinning weights: the 8 strongest influences per vertex, normalized
		if (mesh->HasBones() && data.Rig) {
			struct Slots { int IDs[MAX_BONE_INFLUENCES] = {}; float W[MAX_BONE_INFLUENCES] = {}; };
			std::vector<Slots> slots(vertices.size());

			for (uint32_t b = 0; b < mesh->mNumBones; b++) {
				const aiBone* bone = mesh->mBones[b];
				auto it = data.Rig->BoneIndexByName.find(bone->mName.C_Str());
				if (it == data.Rig->BoneIndexByName.end() || it->second >= MAX_BONES) continue;
				const int boneIndex = it->second;

				for (uint32_t w = 0; w < bone->mNumWeights; w++) {
					const uint32_t v = bone->mWeights[w].mVertexId;
					const float weight = bone->mWeights[w].mWeight;
					if (v >= vertices.size() || weight <= 0.0f) continue;
					// replace the weakest slot if this influence is stronger
					Slots& sv = slots[v];
					int slot = 0;
					for (int s = 1; s < MAX_BONE_INFLUENCES; s++)
						if (sv.W[s] < sv.W[slot]) slot = s;
					if (weight > sv.W[slot]) { sv.W[slot] = weight; sv.IDs[slot] = boneIndex; }
				}
			}

			result.BoneIDs.resize(vertices.size());
			result.BoneIDs2.resize(vertices.size());
			result.BoneWeights.resize(vertices.size());
			result.BoneWeights2.resize(vertices.size());
			for (size_t v = 0; v < vertices.size(); v++) {
				Slots& sv = slots[v];
				float sum = 0.0f;
				for (float w : sv.W) sum += w;
				if (sum > 0.0f) for (float& w : sv.W) w /= sum;
				else sv.W[0] = 1.0f;
				result.BoneIDs[v] = { sv.IDs[0], sv.IDs[1], sv.IDs[2], sv.IDs[3] };
				result.BoneWeights[v] = { sv.W[0], sv.W[1], sv.W[2], sv.W[3] };
				result.BoneIDs2[v] = { sv.IDs[4], sv.IDs[5], sv.IDs[6], sv.IDs[7] };
				result.BoneWeights2[v] = { sv.W[4], sv.W[5], sv.W[6], sv.W[7] };
			}
		}

		return result;
	}

	static void ProcessNode(ModelData& data, const aiNode* node, const aiScene* scene, const glm::mat4& parentTransform)
	{
		// Accumulate this node's transform with the parent
		glm::mat4 nodeTransform = AiMatrix4x4ToGlm(node->mTransformation);
		glm::mat4 globalTransform = parentTransform * nodeTransform;

		// Process all the node's meshes
		for (uint32_t i = 0; i < node->mNumMeshes; i++)
		{
			const aiMesh* mesh = scene->mMeshes[node->mMeshes[i]];
			// Skinned meshes stay in bind space: bone offset matrices expect untransformed vertices
			const bool skinned = mesh->HasBones() && data.Rig;
			data.Meshes.push_back(ProcessMesh(data, mesh, skinned ? glm::mat4(1.0f) : globalTransform));
		}

		// Process children nodes
		for (uint32_t i = 0; i < node->mNumChildren; i++)
		{
			ProcessNode(data, node->mChildren[i], scene, globalTransform);
		}
	}

	bool ImportModelData(const std::string& path, const ModelImportOptions& options, ModelData& data)
	{
		Assimp::Importer importer;
		importer.SetPropertyInteger("PP_LBW_MAX_WEIGHTS", MAX_BONE_INFLUENCES);

		std::string ext = std::filesystem::path(path).extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
		const bool gltf = (ext == ".gltf" || ext == ".glb");
		const std::string stem = std::filesystem::path(path).stem().string();   // names what is extracted from it

		unsigned int flags =
			aiProcess_Triangulate |
			aiProcess_JoinIdenticalVertices |
			aiProcess_LimitBoneWeights;   // at most 8 bone influences per vertex (AI_CONFIG_PP_LBW_MAX_WEIGHTS below)
		if (options.GenerateNormals) flags |= aiProcess_GenSmoothNormals;
		if (options.GenerateTangents) flags |= aiProcess_CalcTangentSpace;
		if (options.Optimize) flags |= aiProcess_OptimizeMeshes | aiProcess_ImproveCacheLocality;
		if (options.FlipUVs) flags |= aiProcess_FlipUVs;

		// Textures are loaded flipped (stbi_set_flip_vertically_on_load(1), OpenGL convention): UVs with the
		// origin bottom-left. OBJ/FBX/DAE have it; assimp's glTF importer flips glTF's top-left UVs itself.

		const aiScene* scene = importer.ReadFile(path, flags);

		if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode)
		{
			LNX_LOG_ERROR("ERROR::ASSIMP::{0}", importer.GetErrorString());
			return false;
		}

		const std::string directory = ModelDirectory(path);
		auto resolve = [&](const std::string& reference) { return Reference(data, directory, stem, reference, scene); };

		// Every map of the model, so the library prepares the files together
		std::unordered_set<std::string> seen;
		for (uint32_t m = 0; m < scene->mNumMaterials; m++) {
			const aiMaterial* mat = scene->mMaterials[m];
			for (int t = aiTextureType_NONE + 1; t <= AI_TEXTURE_TYPE_MAX; t++) {
				const aiTextureType type = static_cast<aiTextureType>(t);
				const bool color = IsColorTexture(type);
				for (uint32_t i = 0; i < mat->GetTextureCount(type); i++) {
					aiString str;
					mat->GetTexture(type, i, &str);
					if (str.length == 0) continue;
					if (!seen.insert(std::string(str.C_Str()) + (color ? "|srgb" : "")).second) continue;
					if (!resolve(str.C_Str()).empty()) data.Images.push_back({ str.C_Str(), color });
				}
			}
		}

		BuildSkeleton(data, scene, options.Transform);   // before meshes: they map bone names -> indices

		// One entry per assimp material, so meshes share them by index
		for (unsigned int i = 0; i < scene->mNumMaterials; i++) {
			ModelMaterialData matData = AssimpMaterialReader::Read(*scene->mMaterials[i], gltf, resolve);
			for (unsigned int k = 0; k < scene->mNumMeshes && !matData.VertexColors; k++)
				matData.VertexColors = scene->mMeshes[k]->mMaterialIndex == i && scene->mMeshes[k]->HasVertexColors(0);
			data.Materials.push_back(std::move(matData));
			data.Maps.push_back(ReadMaps(*scene->mMaterials[i]));
			for (const ModelMapUse& use : data.Maps.back()) resolve(use.Reference);
		}

		ProcessNode(data, scene->mRootNode, scene, options.Transform);
		if (options.Weld) {
			size_t before = 0, after = 0;
			for (ModelMeshData& mesh : data.Meshes) {
				before += mesh.Vertices.size();
				if (WeldVertices(mesh) && options.Optimize) OptimizeVertexOrder(mesh);
				after += mesh.Vertices.size();
			}
			if (after < before) LNX_LOG_INFO("{0}: {1} vertices joined into {2}", stem, before, after);
		}
		LoadAnimations(data, scene);
		LoadLights(data, scene, options.Transform);
		return true;
	}

	bool LoadModelData(const std::string& path, const ModelImportOptions& options,
		const std::filesystem::path& cacheDirectory, const std::filesystem::path& projectDirectory, ModelData& out)
	{
		// Another assimp may read a file differently
		const uint32_t importer = aiGetVersionMajor() * 1000000 + aiGetVersionMinor() * 1000 + aiGetVersionPatch();
		if (ModelCache::Read(cacheDirectory, projectDirectory, path, options, importer, out)) return true;

		const auto stamps = cacheDirectory.empty() ? std::vector<ModelCache::FileStamp>() : ModelCache::Stamp(path);
		ModelData data;
		if (!ImportModelData(path, options, data)) return false;
		ModelCache::Write(cacheDirectory, projectDirectory, path, options, importer, stamps, data);
		out = std::move(data);
		return true;
	}

}
