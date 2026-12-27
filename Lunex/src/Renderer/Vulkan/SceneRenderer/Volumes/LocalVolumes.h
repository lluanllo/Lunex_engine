#pragma once

/**
 * @file LocalVolumes.h
 * @brief The GPU side of the local volumes (smoke, clouds, particle media): raster/volume/bake.comp
 * writes the medium of each volume that changed into its brick of a 3D atlas (scattering,
 * extinction) and the densest voxel of each into the majorants. The raster's volume pass marches the
 * atlas; the path tracer tracks through it (the majorants bound its density).
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/Image3D.h"
#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"

#include <array>
#include <vector>

namespace Lunex::VulkanScene {

	class LocalVolumes {
	public:
		// The atlas exists from the start (a single voxel until a volume needs the full one): the frame's
		// descriptors always have an image
		bool EnsureResources();
		// Before the frame's descriptors are written: the atlas big enough for `count` volumes
		void Prepare(uint32_t count);
		// Bakes those of `volumes` whose brick is out of date, from `buffer` (the same volumes in the frame's buffer,
		// shared/local_volumes.glsl layout); the descriptor set comes from `pool`. Leaves the atlas readable by the
		// fragment, compute and ray tracing shaders
		void Bake(VkCommandBuffer cmd, VkDescriptorPool pool, VkBuffer buffer, const std::vector<GPUVolume>& volumes);

		VkImageView GetAtlasView() const { return m_Atlas ? m_Atlas->GetView() : VK_NULL_HANDLE; }
		VkSampler GetSampler() const;
		VkBuffer GetMajorants() const { return m_Majorants.Handle; }

	private:
		bool CreateAtlas(uint32_t depth);
		bool IsBaked(size_t brick, const GPUVolume& volume) const;

		std::unique_ptr<Image3D> m_Atlas;
		bool m_Cleared = false;         // the atlas holds no medium (nothing baked since it was cleared)
		struct Brick { GPUVolume Volume; bool Baked = false; };
		std::array<Brick, kMaxVolumes> m_Bricks;   // what each brick of the atlas holds
		Buffer m_Majorants;
		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		VkPipeline m_Pipeline = VK_NULL_HANDLE;
		bool m_Failed = false;
	};

}
