#include "stpch.h"
#include "BindlessTextures.h"

#include "Renderer/Vulkan/PathTracer/TraceGpuTypes.h"

namespace Lunex::PathTrace {

	bool BindlessTextures::Create(VkDescriptorSetLayout layout) {
		const VkDevice dev = VulkanContext::Get().GetDevice();
		const VkDescriptorPoolSize size{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaxTextures };
		VkDescriptorPoolCreateInfo pool{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
		pool.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
		pool.maxSets = 1;
		pool.poolSizeCount = 1;
		pool.pPoolSizes = &size;
		vkCreateDescriptorPool(dev, &pool, nullptr, &m_Pool);
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = m_Pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &layout;
		if (vkAllocateDescriptorSets(dev, &alloc, &m_Set) != VK_SUCCESS) return false;

		const uint32_t white = 0xFFFFFFFF, black = 0xFF000000;
		m_White = CreateRef<VulkanTexture2D>(RHI::TextureDesc(1, 1, RHI::TextureFormat::RGBA8), &white, 4);
		m_Black = CreateRef<VulkanTexture2D>(RHI::TextureDesc(1, 1, RHI::TextureFormat::RGBA8), &black, 4);
		for (uint32_t i = kMaxTextures - 1; i > 0; i--) m_FreeSlots.push_back(i);
		VkDescriptorImageInfo image{ m_White->GetDefaultSampler(), m_White->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
		VkWriteDescriptorSet w{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_Set, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &image, nullptr, nullptr };
		vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);
		return true;
	}

	uint32_t BindlessTextures::IndexOf(VulkanTexture2D* t, uint64_t tick) {
		if (!t) return 0;
		auto it = m_Slots.find(t->GetSerial());
		if (it != m_Slots.end()) { it->second.LastUsed = tick; return it->second.Index; }
		if (m_FreeSlots.empty()) return 0;
		const uint32_t slot = m_FreeSlots.back();
		m_FreeSlots.pop_back();
		VkDescriptorImageInfo image{ t->GetDefaultSampler(), t->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
		VkWriteDescriptorSet w{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_Set, 0, slot, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &image, nullptr, nullptr };
		vkUpdateDescriptorSets(VulkanContext::Get().GetDevice(), 1, &w, 0, nullptr);
		m_Slots[t->GetSerial()] = { slot, tick };
		return slot;
	}

	void BindlessTextures::Purge(uint64_t tick) {
		for (auto it = m_Slots.begin(); it != m_Slots.end();) {
			if (tick - it->second.LastUsed > 300) { m_FreeSlots.push_back(it->second.Index); it = m_Slots.erase(it); }
			else ++it;
		}
	}

}
