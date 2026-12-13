#include "stpch.h"
#include "GraphParamsBinding.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/SceneResources.h"
#include "Assets/Materials/MaterialGraphCompiler.h"

#include <algorithm>
#include <cstring>

namespace Lunex::VulkanScene {

	VkDescriptorPool GraphParamsBinding::Pool() {
		static VkDescriptorPool pool = [] {
			const VkDescriptorPoolSize size{ VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 64 };
			VkDescriptorPoolCreateInfo info{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
			info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
			info.maxSets = 64;
			info.poolSizeCount = 1;
			info.pPoolSizes = &size;
			VkDescriptorPool created = VK_NULL_HANDLE;
			vkCreateDescriptorPool(VulkanContext::Get().GetDevice(), &info, nullptr, &created);
			return created;
		}();
		return pool;
	}

	VkDescriptorSet GraphParamsBinding::Upload(SceneResources& r, const std::vector<glm::vec4>& params) {
		const VkDevice dev = VulkanContext::Get().GetDevice();
		// This frame slot's buffer: the GPU finished with it (its fence was waited)
		const uint32_t frame = VulkanContext::Get().GetFrameIndex();
		const VkDeviceSize bytes = MaterialGraph::kMaxGraphParams * sizeof(glm::vec4);
		if (!m_Params[frame].Handle) {
			if (!Pool()) return VK_NULL_HANDLE;
			m_Params[frame] = CreateHostBuffer(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = Pool();
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &r.Pipelines.GraphSetLayout;
			if (vkAllocateDescriptorSets(dev, &alloc, &m_Sets[frame]) != VK_SUCCESS) { m_Sets[frame] = VK_NULL_HANDLE; return VK_NULL_HANDLE; }
			VkDescriptorBufferInfo info{ m_Params[frame].Handle, 0, bytes };
			VkWriteDescriptorSet write{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_Sets[frame], 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, nullptr, &info, nullptr };
			vkUpdateDescriptorSets(dev, 1, &write, 0, nullptr);
		}
		if (!m_Sets[frame] || !m_Params[frame].Memory.Mapped) return VK_NULL_HANDLE;
		std::memset(m_Params[frame].Memory.Mapped, 0, static_cast<size_t>(bytes));
		std::memcpy(m_Params[frame].Memory.Mapped, params.data(), std::min<size_t>(params.size() * sizeof(glm::vec4), static_cast<size_t>(bytes)));
		return m_Sets[frame];
	}

	void GraphParamsBinding::Release() {
		const VkDevice dev = VulkanContext::Get().GetDevice();
		const VkDescriptorPool pool = Pool();
		for (uint32_t f = 0; f < kFramesInFlight; f++) {
			const VkDescriptorSet set = m_Sets[f];
			if (set) VulkanContext::Get().DeferDelete([dev, pool, set] { vkFreeDescriptorSets(dev, pool, 1, &set); });
			m_Sets[f] = VK_NULL_HANDLE;
			DestroyBuffer(m_Params[f]);
		}
	}

}
