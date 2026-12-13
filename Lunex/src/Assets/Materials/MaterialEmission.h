#pragma once

/**
 * @file MaterialEmission.h
 * @brief What a node material really emits, for the lights made from emissive meshes
 *
 * Constant emission is evaluated on the CPU. When it depends on masks, textures or any other
 * node, the graph is rendered once to a small image in UV space and read back; the image is then
 * spread over the triangles of the mesh, so only the parts that glow become a light.
 */

#include "Core/Core.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class MaterialAsset;
	class Mesh;

	// Emitted radiance over the UV square (row 0 = v 0)
	struct EmissionMap {
		static constexpr int kSize = 64;
		std::vector<glm::vec3> Pixels;
		uint64_t ID = 0;             // unique per bake
		bool Black = true;
		glm::vec4 UV{ 1.0f, 1.0f, 0.0f, 0.0f };   // tiling (xy) and offset (zw) applied to the mesh UVs before the lookup

		glm::vec3 Sample(glm::vec2 uv) const;
	};

	// The emissive part of a mesh, in its local space
	struct EmissiveRegion {
		glm::vec3 Min{ 0.0f }, Max{ 0.0f };
		glm::vec3 Radiance{ 0.0f };  // average over the region: same total light as the real pattern
		bool Valid = false;
	};

	class MaterialEmission {
	public:
		using Overrides = std::unordered_map<std::string, glm::vec4>;

		// Latest bake of a material (queued when missing or out of date; null until it is ready)
		static Ref<const EmissionMap> Get(const Ref<MaterialAsset>& asset, const Overrides* overrides);
		// Runs queued bakes. Called by the renderers while a frame is being recorded
		static void Process();

		// Classic materials: the emission image times its color, as a map (cached; null when the file cannot be read)
		static Ref<const EmissionMap> ImageMap(const std::string& path, const glm::vec3& scale, const glm::vec4& uvTilingOffset);

		static EmissiveRegion RegionOf(const std::vector<Ref<Mesh>>& meshes, const Ref<const EmissionMap>& map);
	};

}
