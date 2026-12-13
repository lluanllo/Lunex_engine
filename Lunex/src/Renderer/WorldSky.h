#pragma once

/**
 * @file WorldSky.h
 * @brief The sky of the world when it is more than a color or an HDRI file: the GLSL of its node
 * graph and that graph's data, for a renderer to bake into its environment image.
 *
 * World::Apply sets it (the renderers never include Scene). Empty Code: the sky is the plain
 * color or the HDRI file SkyboxRenderer holds.
 */

#include "Core/Core.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex {

	class Texture2D;

	struct SkyGraph {
		std::string Code;                       // defines LnxBSDF lnx_evaluate_graph(): its Emission is the sky
		uint64_t CodeHash = 0;
		std::vector<glm::vec4> Params;          // slot 0 = time, then the graph's params
		std::vector<Ref<Texture2D>> Textures;
		bool Animated = false;                  // reads the time: baked again while it runs
		uint64_t Version = 0;                   // grows with every change

		bool IsEmpty() const { return Code.empty(); }
	};

	class WorldSky {
	public:
		static void Set(SkyGraph sky) {
			sky.Version = Current().Version + 1;
			Current() = std::move(sky);
		}
		static void Clear() { if (!Current().IsEmpty()) Set(SkyGraph{}); }
		static const SkyGraph& Get() { return Current(); }

	private:
		static SkyGraph& Current() { static SkyGraph sky; return sky; }
	};

}
