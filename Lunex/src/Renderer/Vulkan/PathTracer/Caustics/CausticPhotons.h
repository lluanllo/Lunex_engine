#pragma once

/**
 * @file CausticPhotons.h
 * @brief Caustics by photons: the photon map (a hashed grid of cells) and what has been learnt of
 * the objects able to focus light (the paths that meet them tell whether light goes through).
 * The map describes itself for readers outside the tracer (the raster's caustics): Params holds
 * the radius, cells per unit and photon count of the frame that filled it.
 */

#include "Renderer/Vulkan/PathTracer/Core/TraceBuffer.h"

#include <glm/glm.hpp>

#include <unordered_map>
#include <vector>

namespace Lunex::PathTrace {

	class CausticPhotons {
	public:
		struct Caster {
			bool IsCaster = false;
			uint32_t Misses = 0;
			float Seen = 1.0f;   // how much paths have met it lately
		};

		void Create();
		// Grows the photon buffer for this frame's photons
		void Reserve(uint32_t photons);
		// Radius, cells per unit, photons of this frame's map (radius 0: none). Outside rendering
		void WriteParams(VkCommandBuffer cmd, const glm::vec4& params);
		// What the map was traced for: a frame with the same key (not 0) can keep it
		void Filled(uint64_t key) { m_Key = key; }
		bool Holds(uint64_t key) const { return key != 0 && key == m_Key; }

		// What the paths of a past frame found on every instance: two counters each (hits, hits that let light through)
		void Learn(const std::vector<uint64_t>& ids, const uint32_t* seen);
		bool IsKnown(uint64_t id) const { return m_Known.count(id) != 0; }
		float SeenOf(uint64_t id) { return m_Known[id].Seen; }

		const Buf& GetHeads() const { return m_Heads; }
		const Buf& GetPhotons() const { return m_Photons; }
		const Buf& GetParams() const { return m_Params; }

	private:
		Buf m_Heads, m_Photons, m_Params;
		std::unordered_map<uint64_t, Caster> m_Known;   // instance id -> what is known
		uint64_t m_Key = 0;
	};

}
