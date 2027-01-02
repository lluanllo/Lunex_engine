#pragma once

/**
 * @file DomainSolids.h
 * @brief What stands in the box of a gas or of a liquid, between one step and the next: the cells of its meshes, made in a
 * worker, and how fast its solids and its sources go.
 */

#include "Renderer/Vulkan/SceneRenderer/Gas/GasTypes.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"

#include <atomic>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Lunex::VulkanScene {

	class DomainSolids {
	public:
		// The cells of its meshes, as they were when a worker finished them; asks for them again when they change
		void Update(GasDomain& domain);
		// The domain is told whether there are any, without asking for more
		void Mark(GasDomain& domain) const;
		// Gives its sources and its solids their speed, from where they were at the last step; solids that stand still are left out, unless
		// something has to push them (a liquid)
		void Move(GasDomain& domain, float seconds, bool keepStill = false);
		// Where things were says nothing of how fast they go now
		void Forget() { m_Placed.clear(); }
		void Release();

		VkBuffer Cells() const { return m_Bits.Handle; }   // one bit each. Null: there are none

	private:
		struct Job {
			std::vector<GasSolidMesh> Meshes;
			std::vector<std::shared_ptr<const Model>> KeepAlive;
			glm::ivec3 Cells{ 0 };
			std::vector<uint32_t> Bits;
			std::atomic<bool> Done{ false };
			uint64_t Key = 0;
		};
		Buffer m_Bits;
		uint64_t m_Key = 0;                              // what m_Bits holds
		std::shared_ptr<Job> m_Job;
		std::unordered_map<int, glm::mat4> m_Placed;     // entity -> where it was at the last step
	};

}
