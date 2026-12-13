#include "stpch.h"
#include "ModelSummary.h"

#include "TextureReference.h"

#include <assimp/Importer.hpp>
#include <assimp/scene.h>

#include <limits>
#include <unordered_set>

namespace Lunex {

	namespace {

		glm::mat4 ToGlm(const aiMatrix4x4& m) {
			return glm::mat4(
				m.a1, m.b1, m.c1, m.d1,
				m.a2, m.b2, m.c2, m.d2,
				m.a3, m.b3, m.c3, m.d3,
				m.a4, m.b4, m.c4, m.d4);
		}

		void AddBounds(const aiScene* scene, const aiNode* node, const glm::mat4& parent, ModelSummary& summary) {
			const glm::mat4 transform = parent * ToGlm(node->mTransformation);
			for (uint32_t i = 0; i < node->mNumMeshes; i++) {
				const aiMesh* mesh = scene->mMeshes[node->mMeshes[i]];
				for (uint32_t v = 0; v < mesh->mNumVertices; v++) {
					const glm::vec3 p = glm::vec3(transform * glm::vec4(mesh->mVertices[v].x, mesh->mVertices[v].y, mesh->mVertices[v].z, 1.0f));
					summary.BoundsMin = glm::min(summary.BoundsMin, p);
					summary.BoundsMax = glm::max(summary.BoundsMax, p);
				}
			}
			for (uint32_t c = 0; c < node->mNumChildren; c++) AddBounds(scene, node->mChildren[c], transform, summary);
		}

	}

	uint32_t ModelSummary::MissingImages() const {
		uint32_t missing = 0;
		for (const Image& image : Images) missing += image.Found ? 0 : 1;
		return missing;
	}

	ModelSummary ModelSummary::Read(const std::filesystem::path& path) {
		ModelSummary summary;
		Assimp::Importer importer;
		// No post-processing: only what the file holds, as fast as it can be read
		const aiScene* scene = importer.ReadFile(path.string(), 0);
		if (!scene || !scene->mRootNode) {
			summary.Error = importer.GetErrorString();
			return summary;
		}
		summary.Valid = true;

		std::unordered_set<std::string> bones;
		for (uint32_t m = 0; m < scene->mNumMeshes; m++) {
			const aiMesh* mesh = scene->mMeshes[m];
			summary.Vertices += mesh->mNumVertices;
			for (uint32_t f = 0; f < mesh->mNumFaces; f++)
				if (mesh->mFaces[f].mNumIndices >= 3) summary.Triangles += mesh->mFaces[f].mNumIndices - 2;
			for (uint32_t b = 0; b < mesh->mNumBones; b++) bones.insert(mesh->mBones[b]->mName.C_Str());
		}
		summary.Meshes = scene->mNumMeshes;
		summary.Bones = static_cast<uint32_t>(bones.size());
		summary.Lights = scene->mNumLights;
		summary.Cameras = scene->mNumCameras;

		summary.BoundsMin = glm::vec3(std::numeric_limits<float>::max());
		summary.BoundsMax = glm::vec3(std::numeric_limits<float>::lowest());
		AddBounds(scene, scene->mRootNode, glm::mat4(1.0f), summary);
		if (summary.BoundsMin.x > summary.BoundsMax.x) summary.BoundsMin = summary.BoundsMax = glm::vec3(0.0f);

		const std::string directory = path.parent_path().generic_string();
		std::unordered_set<std::string> seen;
		for (uint32_t m = 0; m < scene->mNumMaterials; m++) {
			const aiMaterial* material = scene->mMaterials[m];
			Material entry;
			entry.Name = material->GetName().C_Str();
			if (entry.Name.empty()) entry.Name = "Material " + std::to_string(m);
			for (int t = aiTextureType_NONE + 1; t <= aiTextureType_UNKNOWN; t++) {
				const aiTextureType type = static_cast<aiTextureType>(t);
				for (uint32_t i = 0; i < material->GetTextureCount(type); i++) {
					aiString reference;
					material->GetTexture(type, i, &reference);
					entry.Textures++;
					if (reference.length == 0 || !seen.insert(reference.C_Str()).second) continue;
					Image image;
					image.Reference = reference.C_Str();
					image.Embedded = image.Reference[0] == '*' || scene->GetEmbeddedTexture(reference.C_Str()) != nullptr;
					image.Found = image.Embedded || !TextureReference::Find(directory, image.Reference).empty();
					summary.Images.push_back(std::move(image));
				}
			}
			summary.Materials.push_back(std::move(entry));
		}

		for (uint32_t a = 0; a < scene->mNumAnimations; a++) {
			const aiAnimation* animation = scene->mAnimations[a];
			summary.Animations.push_back(animation->mName.length > 0 ? animation->mName.C_Str() : "Animation " + std::to_string(a));
		}
		return summary;
	}

}
