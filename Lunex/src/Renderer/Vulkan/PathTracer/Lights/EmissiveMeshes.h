#pragma once

/**
 * @file EmissiveMeshes.h
 * @brief Meshes that emit light are sampled as lights: their triangles are chosen by area, from a
 * CDF per mesh (with the place where the search of every part of it starts).
 */

#include "Renderer/Vulkan/PathTracer/Core/TraceBuffer.h"

#include <unordered_map>

namespace Lunex {
	class Mesh;
}

namespace Lunex::PathTrace {

	struct EmissiveMesh {
		Buf Cdf;
		float Area = 0.0f;       // of the mesh, in its own space
		uint64_t LastUsed = 0;
	};

	class EmissiveMeshes {
	public:
		// The CDF of the mesh (made on first use)
		const EmissiveMesh& Get(uint64_t meshKey, const Mesh& mesh, uint64_t tick);
		void Purge(uint64_t tick);

	private:
		std::unordered_map<uint64_t, EmissiveMesh> m_Meshes;
	};

}
