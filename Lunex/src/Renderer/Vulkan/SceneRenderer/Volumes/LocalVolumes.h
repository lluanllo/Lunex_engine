#pragma once

/**
 * @file LocalVolumes.h
 * @brief The GPU side of the local volumes (smoke, clouds, particle media): every frame
 * raster/volume/bake.comp writes each volume's medium into its brick of a 3D atlas (scattering,
 * extinction) and the densest voxel of each into the majorants. The raster's volume pass marches the
 * atlas; the path tracer tracks through it (the majorants bound its density).
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"

namespace Lunex::VulkanScene {

	class LocalVolumes {
	public:
		// The atlas exists from the start (a single voxel until a volume needs the full one): the frame's
		// descriptors always have an image
		bool EnsureResources();
		// Before the frame's descriptors are written: the atlas big enough for `count` volumes
		void Prepare(uint32_t count);
		// Bakes `count` volumes from `volumes` (the frame's buffer, shared/local_volumes.glsl layout); the descriptor
		// set comes from `pool`. Leaves the atlas readable by the fragment, compute and ray tracing shaders
		void Bake(VkCommandBuffer cmd, VkDescriptorPool pool, VkBuffer volumes, uint32_t count);

		VkImageView GetAtlasView() const { return m_View; }
		VkSampler GetSampler() const;
		VkBuffer GetMajorants() const { return m_Majorants.Handle; }

	private:
		bool CreateAtlas(uint32_t depth);
		void DestroyAtlas();

		VkImage m_Image = VK_NULL_HANDLE;
		VkImageView m_View = VK_NULL_HANDLE;
		Allocation m_Memory;
		uint32_t m_Depth = 0;           // voxels deep (kVolumeBrick per volume; 1 while unused)
		bool m_Cleared = false;         // the atlas holds no medium (nothing baked since it was cleared)
		bool m_Fresh = true;            // created since the last bake: its layout is still undefined
		Buffer m_Majorants;
		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		VkPipeline m_Pipeline = VK_NULL_HANDLE;
		bool m_Failed = false;
	};

}
