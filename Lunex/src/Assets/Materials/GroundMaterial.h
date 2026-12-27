#pragma once

/**
 * @file GroundMaterial.h
 * @brief The material of snow, sand, ash or mud, made with nodes. It reads the colours that BuildLooseTile leaves in the
 * vertices: red, how packed it is; blue, how deep its prints are; alpha, how stirred up it is.
 */

#include "Core/Core.h"

#include <glm/glm.hpp>

#include <string>

namespace Lunex {

	class MaterialAsset;

	struct GroundLook {
		glm::vec3 Color{ 0.8f }, PackedColor{ 0.6f };
		float Roughness = 0.7f, Glow = 0.0f, Sparkle = 0.0f;
		float Grain = 0.01f;                 // metres
		float Lumps = 0.0f;                  // metres across, of those that are where it is stirred up
		bool operator==(const GroundLook&) const = default;
	};

	// All of them share one shader: what changes are its values. `surface`: for footsteps
	Ref<MaterialAsset> CreateGroundMaterial(const GroundLook& look, const std::string& surface);
	// The same material with other values: nothing is compiled
	void SetGroundLook(MaterialAsset& material, const GroundLook& look);

}
