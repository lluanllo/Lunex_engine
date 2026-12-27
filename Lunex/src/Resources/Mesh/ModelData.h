#pragma once

/**
 * @file ModelData.h
 * @brief A model file as plain data: the CPU half of loading a model. It touches no GPU and no
 * texture, so it runs on any thread; Model makes meshes and textures from it on the main thread.
 * ModelCache keeps it in the project's Cache/Models.
 *
 * Textures are the references the model file writes (they are looked for next to the model when
 * the Model is made), so the data holds no path of this machine.
 */

#include "ModelMaterialData.h"
#include "VertexData.h"
#include "Core/Core.h"
#include "Resources/Animation/Animation.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace Lunex {

	/// How a model file becomes meshes (the import settings of its mesh asset)
	struct ModelImportOptions {
		glm::mat4 Transform{ 1.0f };   // applied to every vertex; skinned meshes get it through the skeleton
		bool FlipUVs = false;
		bool GenerateNormals = true;    // smooth normals for meshes that have none
		bool GenerateTangents = true;   // needed by normal maps
		bool Optimize = true;           // merges meshes and reorders triangles for the vertex cache
		bool Weld = false;              // joins vertices that are the same (VertexWeld): their numbers change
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

	/// One of the maps a submesh draws with
	struct ModelMapUse {
		uint8_t Slot = 0;      // diffuse, normal, metallic, roughness, ao, emissive
		uint8_t Choice = 0;    // the kinds of map a slot takes, in order: the first with a texture that loads wins
		bool Color = false;    // sRGB
		std::string Reference;
	};

	struct ModelImage {
		std::string Reference;
		bool Color = false;
	};

	struct ModelMeshData {
		std::vector<Vertex> Vertices;
		std::vector<uint32_t> Indices;
		std::vector<glm::ivec4> BoneIDs, BoneIDs2;       // empty unless skinned
		std::vector<glm::vec4> BoneWeights, BoneWeights2;
		std::vector<MorphTarget> MorphTargets;
		uint32_t Material = 0;
	};

	struct ModelData {
		std::vector<ModelMeshData> Meshes;
		std::vector<ModelMaterialData> Materials;        // their texture paths are references until the Model is made
		std::vector<std::vector<ModelMapUse>> Maps;      // per material
		std::vector<ModelImage> Images;                  // every map of the file, to load them together
		std::map<std::string, std::string> Embedded;     // "*0" -> the file written for it, from the model's folder
		Ref<Skeleton> Rig;
		std::vector<Ref<AnimationClip>> Animations;
		std::vector<ModelLight> Lights;
	};

	// The folder of a model path (either separator: an extracted game's paths mix them)
	inline std::string ModelDirectory(const std::string& path) {
		const size_t slash = path.find_last_of("/\\");
		return slash == std::string::npos ? std::string(".") : path.substr(0, slash);
	}

	// Reads the file with assimp. False when it cannot be read
	bool ImportModelData(const std::string& path, const ModelImportOptions& options, ModelData& out);

	// From the cache when it is up to date, else imported (and cached). An empty cache folder: no cache.
	// Safe on any thread, as long as two do not read the same model at once
	bool LoadModelData(const std::string& path, const ModelImportOptions& options,
		const std::filesystem::path& cacheDirectory, const std::filesystem::path& projectDirectory, ModelData& out);

}
