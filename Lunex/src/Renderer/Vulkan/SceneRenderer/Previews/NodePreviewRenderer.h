#pragma once

/**
 * @file NodePreviewRenderer.h
 * @brief Material node previews: each graph editor (owner) gets an RGBA8 atlas whose tiles are
 * drawn by its preview shader (lnx_preview(target) from CompilePreviews), one fullscreen
 * triangle per tile, with that frame's parameters.
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {
	class Texture2D;
}

namespace Lunex::VulkanScene {

	struct SceneResources;

	class NodePreviewRenderer {
	public:
		static NodePreviewRenderer& Get();

		// ImGui texture ID of the owner's atlas (0 = failed)
		uint32_t Render(SceneResources& resources, const void* owner, const std::string& code, uint64_t codeHash, const std::vector<glm::vec4>& params,
			const std::vector<Ref<Texture2D>>& textures, uint32_t count, uint32_t cols, uint32_t tile);
		void Release(const void* owner);
		// The owner's atlas (null: none)
		VulkanTexture2D* GetAtlas(const void* owner) const;

	private:
		struct Atlas {
			Ref<VulkanTexture2D> Image;
			Buffer Params[kFramesInFlight];
			VkDescriptorSet ParamSet[kFramesInFlight] = {};
		};

		VkPipeline GetPipeline(SceneResources& resources, const std::string& code, uint64_t hash);
		// This frame slot's params buffer of the atlas (created on first use); false when it cannot be
		bool UploadParams(SceneResources& resources, Atlas& atlas, const std::vector<glm::vec4>& params);

		VkShaderModule m_VS = VK_NULL_HANDLE;
		VkDescriptorPool m_Pool = VK_NULL_HANDLE;
		std::unordered_map<uint64_t, VkPipeline> m_Pipelines;   // code hash -> pipeline (null = failed)
		std::unordered_map<const void*, Atlas> m_Atlases;
	};

}
