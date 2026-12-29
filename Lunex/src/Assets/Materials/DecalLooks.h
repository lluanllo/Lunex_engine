#pragma once

/**
 * @file DecalLooks.h
 * @brief Materials ready for decals (DecalComponent), made with nodes: holes, cracks, stains. Each one is different in every
 * place it is put, because its noise starts at the decal's position.
 */

#include "Core/Core.h"

#include <glm/glm.hpp>

#include <span>

namespace Lunex {

	class MaterialAsset;

	namespace DecalLooks {
		struct Look {
			const char* Name;
			const char* Help;
			glm::vec3 Size;        // meters: width, depth, length
			int Kind;
		};
		std::span<const Look> All();
		Ref<MaterialAsset> Create(const Look& look);
	}

}
