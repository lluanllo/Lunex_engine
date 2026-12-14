#pragma once

/**
 * @file EmissiveMeshes.h
 * @brief Meshes that emit light are sampled as lights: their triangles are chosen from a CDF per mesh
 * (with the place where the search of every part of it starts). By area when the emission is the same
 * everywhere; by the light each triangle gives when it follows a mask or an image (the bake of the
 * material), so the parts that do not glow are hardly ever chosen.
 */

#include "Renderer/Vulkan/PathTracer/Core/TraceBuffer.h"

#include <unordered_map>
#include <vector>

namespace Lunex {
	class Mesh;
	struct EmissionMap;
}

namespace Lunex::PathTrace {

	struct EmissiveMesh {
		Buf Cdf;
		float Area = 0.0f;       // of the mesh, in its own space
		uint64_t MapID = 0;      // bake the CDF follows (0: by area)
		uint64_t BuiltAt = 0;
		uint64_t LastUsed = 0;
	};

	class EmissiveMeshes {
	public:
		// The CDF of the mesh (made on first use, and again when the bake of its emission changes)
		const EmissiveMesh& Get(uint64_t meshKey, const Mesh& mesh, const EmissionMap* map, uint64_t tick);
		void Purge(uint64_t tick);

		// Weight of every triangle: its area, times what it emits when there is a map (tests)
		static std::vector<double> TriangleWeights(const Mesh& mesh, const EmissionMap* map);

	private:
		std::unordered_map<uint64_t, EmissiveMesh> m_Meshes;
	};

}
