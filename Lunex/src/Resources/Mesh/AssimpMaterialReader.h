#pragma once

/**
 * @file AssimpMaterialReader.h
 * @brief Reads an assimp material into ModelMaterialData: every glTF 2.0 property assimp keeps
 * (factors, texture slots with their UV set, transform and sampler, alpha, KHR extensions), and the
 * usual maps of the other formats.
 */

#include "ModelMaterialData.h"

#include <functional>
#include <string>

struct aiMaterial;

namespace Lunex::AssimpMaterialReader {

	// File reference of the material ("*3" for an embedded texture) -> absolute path ("" = unusable)
	using ResolveTexture = std::function<std::string(const std::string& reference)>;

	// `gltf`: the file is glTF, whose texture transforms assimp re-expresses (they are read back)
	ModelMaterialData Read(const aiMaterial& material, bool gltf, const ResolveTexture& resolve);

}
