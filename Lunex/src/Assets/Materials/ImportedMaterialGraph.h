#pragma once

/**
 * @file ImportedMaterialGraph.h
 * @brief The node graph of a material that comes from a model file (glTF, FBX, OBJ...): the same graph
 * Blender's glTF importer builds, so the material looks as the file describes and stays editable.
 *
 *   Principled BSDF   base color x texture (alpha cut or blended), metallic / roughness from the packed
 *                     texture (G, B), normal map with its scale, occlusion with its strength, emission x
 *                     strength, IOR, specular level and tint, transmission, coat (+ its normal), sheen,
 *                     anisotropy (+ its direction texture)
 *   Emission          unlit materials (mixed with Transparent when they have alpha)
 *   Volume Absorption KHR_materials_volume: attenuation color, 1 / attenuation distance
 *   Image Texture     one per file and sampling: color space, Closest for nearest filtering, extension
 *                     from the wrap mode, a Mapping node for its texture transform
 */

#include "Graph/NodeGraph.h"

#include <memory>

namespace Lunex {
	struct ModelMaterialData;
}

namespace Lunex::MaterialGraph {

	std::shared_ptr<Graph::NodeGraph> CreateFromImport(const ModelMaterialData& material);

}
