#pragma once

/**
 * @file MaterialDescriptors.h
 * @brief Texture sets of the materials (descriptor set 1), cached by texture combination, and
 * the packing of a classic (non-graph) material into its GPU form.
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"
#include "RHI/Vulkan/VulkanTexture.h"
#include "Assets/Materials/MaterialAsset.h"

#include <unordered_map>

namespace Lunex {
	class Texture2D;
}

namespace Lunex::VulkanScene {

	// Vulkan image of an engine texture (null: none or not loaded)
	VulkanTexture2D* ToVulkan(const Ref<Texture2D>& texture);

	class MaterialDescriptorCache {
	public:
		void Create(VkDescriptorSetLayout layout, VulkanTexture2D* white, VulkanTexture2D* flatNormal);

		// Set for these textures (missing slots: white, or a flat normal at slot 1)
		VkDescriptorSet Get(VulkanTexture2D* const* textures, uint32_t count, bool flatNormalAt1);

	private:
		VkDescriptorPool m_Pool = VK_NULL_HANDLE;
		VkDescriptorSetLayout m_Layout = VK_NULL_HANDLE;
		VulkanTexture2D* m_White = nullptr;
		VulkanTexture2D* m_FlatNormal = nullptr;
		std::unordered_map<size_t, VkDescriptorSet> m_Sets;
	};

	// Classic material: values into `out`, its 7 maps (albedo, normal, metallic, roughness, ao,
	// emission, layered) into `outTextures` when given; returns their set
	VkDescriptorSet PackClassicMaterial(GPUMaterial& out, const MaterialAsset::MaterialUniformData& u, const Ref<MaterialAsset>& asset,
		MaterialDescriptorCache& sets, VulkanTexture2D** outTextures = nullptr);

}
