#pragma once

/**
 * @file SkyBaker.h
 * @brief Renders the World graph (WorldSky) into an RGBA16F equirect, one direction per pixel
 * (material/world_begin.glsl + the graph + world_end.glsl), and reads it back for the
 * environment: the same path an HDRI file takes from there on.
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/GraphParamsBinding.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

namespace Lunex {
	struct SkyGraph;
}

namespace Lunex::VulkanScene {

	struct SceneResources;

	class SkyBaker {
	public:
		// RGBA half floats as they come from the GPU, row 0 = straight up
		using Done = std::function<void(std::vector<uint8_t>&& pixels, uint32_t width, uint32_t height)>;

		// Records the bake into this frame; `done` gets the pixels once the GPU finished it.
		// False when it cannot be baked (its shader does not compile, no frame being recorded).
		bool Bake(SceneResources& resources, const SkyGraph& sky, float time, uint32_t width, uint32_t height, Done done);

	private:
		VkPipeline GetPipeline(SceneResources& resources, const std::string& code, uint64_t hash);

		VkShaderModule m_VS = VK_NULL_HANDLE;
		std::unordered_map<uint64_t, VkPipeline> m_Pipelines;   // code hash -> pipeline (null = failed)
		GraphParamsBinding m_Params;
		Ref<VulkanTexture2D> m_Target;
	};

}
