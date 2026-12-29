#pragma once

/**
 * @file Looks.h
 * @brief The materials of a recipe: a node graph for each part, made from its surface, colours and light with the nodes of
 * the category Nature (Assets/Materials/NodeTypes/NatureNodeTypes.cpp). A graph like any other: saved as a .lumat it can be
 * changed by hand in the material editor and given back to the part.
 */

#include "Builder.h"
#include "Core/Core.h"

namespace Lunex { class MaterialAsset; }

namespace Lunex::Nature {

	// The moss that grows over the photograph of a bark or a stone, whatever the recipe says: a game takes it with any recipe
	inline constexpr const char* kMossScan = "assets/nature/Moss";

	// Colours and numbers are parameters of the shader: changing them compiles nothing
	void SetLook(MaterialAsset& material, const Part& part, Skin skin);
	// The .lumat of the part if it has one, or its look
	Ref<MaterialAsset> MaterialOf(const Part& part, Skin skin);

}
