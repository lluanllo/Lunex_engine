#pragma once

/**
 * @file ModelMaterialData.h
 * @brief What a model file says about one of its materials: the glTF 2.0 metallic-roughness model
 * and its KHR material extensions, the shape every importer fills (FBX, OBJ... use the subset they have).
 *
 * Plain data: AssimpMaterialReader fills it, MaterialGraph::CreateFromImport turns it into a node graph.
 *
 * Texture coordinates: the mesh UVs of Lunex (origin bottom-left, v up). A texture transform is already
 * expressed in them: uv' = Offset + Rotate(Rotation) * (Scale * uv), Rotation counter-clockwise in radians,
 * which is a Mapping node of type Point.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <string>

namespace Lunex {

	struct ModelTexture {
		enum class Wrap : uint8_t { Repeat, Clamp, Mirror };

		std::string Path;                  // absolute path; empty = no texture
		uint32_t UVSet = 0;                // TEXCOORD_n the texture reads
		glm::vec2 Offset{ 0.0f };
		glm::vec2 Scale{ 1.0f };
		float Rotation = 0.0f;
		bool Closest = false;              // nearest-neighbour filtering (pixel art)
		Wrap WrapU = Wrap::Repeat;
		Wrap WrapV = Wrap::Repeat;

		bool IsSet() const { return !Path.empty(); }
		bool HasTransform() const { return Offset != glm::vec2(0.0f) || Scale != glm::vec2(1.0f) || Rotation != 0.0f; }
	};

	enum class ModelAlphaMode : uint8_t { Opaque, Mask, Blend };

	struct ModelMaterialData {
		std::string Name;                  // empty when the file gives none

		// Metallic-roughness. Base color texture: sRGB, alpha = opacity
		glm::vec4 BaseColor{ 1.0f };
		ModelTexture BaseColorTexture;
		float Metallic = 0.0f;
		float Roughness = 0.5f;
		ModelTexture MetallicRoughnessTexture;   // glTF: G = roughness, B = metallic
		ModelTexture MetallicTexture;            // other formats: one map each, red channel
		ModelTexture RoughnessTexture;
		bool RoughnessFromGlossiness = false;    // the roughness map holds glossiness (1 - roughness) in its alpha

		ModelTexture NormalTexture;
		float NormalScale = 1.0f;
		ModelTexture OcclusionTexture;           // red channel
		float OcclusionStrength = 1.0f;

		glm::vec3 Emissive{ 0.0f };
		float EmissiveStrength = 1.0f;           // KHR_materials_emissive_strength
		ModelTexture EmissiveTexture;            // sRGB

		ModelAlphaMode AlphaMode = ModelAlphaMode::Opaque;
		float AlphaCutoff = 0.5f;
		bool DoubleSided = false;
		bool Unlit = false;                      // KHR_materials_unlit: the base color as is
		bool VertexColors = false;               // a mesh of the material has colors (glTF COLOR_0): they multiply the base color

		float IOR = 1.5f;                        // KHR_materials_ior

		// KHR_materials_specular
		float SpecularFactor = 1.0f;
		ModelTexture SpecularTexture;            // alpha channel
		glm::vec3 SpecularColor{ 1.0f };
		ModelTexture SpecularColorTexture;       // sRGB

		// KHR_materials_transmission + KHR_materials_volume
		float Transmission = 0.0f;
		ModelTexture TransmissionTexture;        // red channel
		float Thickness = 0.0f;                  // 0 = thin walled
		float AttenuationDistance = 0.0f;        // 0 = no absorption (infinite distance)
		glm::vec3 AttenuationColor{ 1.0f };

		// KHR_materials_clearcoat
		float Clearcoat = 0.0f;
		ModelTexture ClearcoatTexture;           // red channel
		float ClearcoatRoughness = 0.0f;
		ModelTexture ClearcoatRoughnessTexture;  // green channel
		ModelTexture ClearcoatNormalTexture;

		// KHR_materials_sheen
		glm::vec3 SheenColor{ 0.0f };
		ModelTexture SheenColorTexture;          // sRGB
		float SheenRoughness = 0.0f;
		ModelTexture SheenRoughnessTexture;      // alpha channel

		// KHR_materials_anisotropy
		float Anisotropy = 0.0f;
		float AnisotropyRotation = 0.0f;         // radians, counter-clockwise from the tangent
		ModelTexture AnisotropyTexture;          // rg = direction, b = strength
	};

}
