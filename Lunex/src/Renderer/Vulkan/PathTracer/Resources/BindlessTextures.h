#pragma once

/**
 * @file BindlessTextures.h
 * @brief Every texture the materials of the scene read, in one bindless descriptor set (set 1,
 * kMaxTextures slots, slot 0 = white). Slots of textures unused for a while are given back.
 */

#include "RHI/Vulkan/VulkanTexture.h"

#include <unordered_map>
#include <vector>

namespace Lunex::PathTrace {

	using namespace RHI::Vk;

	class BindlessTextures {
	public:
		bool Create(VkDescriptorSetLayout layout);

		// Slot of the texture (0 = none, or no slot left)
		uint32_t IndexOf(VulkanTexture2D* texture, uint64_t tick);
		void Purge(uint64_t tick);

		VkDescriptorSet GetSet() const { return m_Set; }
		// 1x1 black: the environment when there is none
		VulkanTexture2D* GetBlack() const { return m_Black.get(); }

	private:
		struct Slot { uint32_t Index = 0; uint64_t LastUsed = 0; };

		VkDescriptorPool m_Pool = VK_NULL_HANDLE;
		VkDescriptorSet m_Set = VK_NULL_HANDLE;
		Ref<VulkanTexture2D> m_White, m_Black;
		std::unordered_map<uint64_t, Slot> m_Slots;   // texture serial -> slot
		std::vector<uint32_t> m_FreeSlots;
	};

}
