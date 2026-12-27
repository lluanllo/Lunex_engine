#include "stpch.h"
#include "LocalVolumes.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"
#include "Log/Log.h"

#include <algorithm>

namespace Lunex::VulkanScene {

	VkSampler LocalVolumes::GetSampler() const {
		return VulkanContext::Get().GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
	}

	bool LocalVolumes::CreateAtlas(uint32_t depth) {
		const uint32_t side = depth > 1 ? kVolumeBrick : 1;   // (a single voxel while unused)
		m_Atlas = Image3D::Create(side, side, depth);
		m_Cleared = false;
		for (Brick& brick : m_Bricks) brick.Baked = false;
		return m_Atlas != nullptr;
	}

	bool LocalVolumes::EnsureResources() {
		if (m_Pipeline) return true;
		if (m_Failed) return false;
		m_Failed = true;   // until everything below exists
		const VkDescriptorSetLayoutBinding b[3] = {
			{ 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr },
			{ 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr },
			{ 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr },
		};
		m_SetLayout = CreateSetLayout(b, 3);
		m_Layout = CreatePipelineLayout({ m_SetLayout }, sizeof(glm::ivec4), VK_SHADER_STAGE_COMPUTE_BIT);
		VkShaderModule cs = CompileModule(RasterShaderSource("volume/bake.comp"), ShaderStage::Compute, "volume/bake.comp");
		VkPipeline pipeline = cs ? CreateComputePipeline(cs, m_Layout) : VK_NULL_HANDLE;
		if (cs) DestroyModule(cs);
		if (!pipeline) { LNX_LOG_ERROR("Local volumes: no bake pipeline, smoke and clouds are not drawn"); return false; }
		m_Majorants = CreateBuffer(kMaxVolumes * sizeof(uint32_t), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
			VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		if (!CreateAtlas(1)) { LNX_LOG_ERROR("Local volumes: no atlas"); return false; }
		m_Pipeline = pipeline;
		m_Failed = false;
		return true;
	}

	void LocalVolumes::Prepare(uint32_t count) {
		if (count == 0 || !EnsureResources() || m_Atlas->GetDepth() >= kVolumeBrick * kMaxVolumes) return;
		if (!CreateAtlas(kVolumeBrick * kMaxVolumes)) { m_Failed = true; m_Pipeline = VK_NULL_HANDLE; LNX_LOG_ERROR("Local volumes: no atlas"); }
	}

	// Whether the brick already holds this medium. The noise that drifts is baked again once it moved a quarter of a
	// voxel; particles move every frame
	bool LocalVolumes::IsBaked(size_t brick, const GPUVolume& volume) const {
		const Brick& b = m_Bricks[brick];
		const GPUVolume& old = b.Volume;
		constexpr float kParticles = 2.0f;   // (GPUVolume::BoundsMin.w)
		if (!b.Baked || volume.BoundsMin.w == kParticles || volume.LocalToWorld != old.LocalToWorld || volume.BoundsMin.w != old.BoundsMin.w ||
			volume.BoundsMax.w != old.BoundsMax.w || volume.Scatter != old.Scatter || volume.Params != old.Params || volume.Noise.w != old.Noise.w) return false;
		if (volume.Noise.w <= 0.0f || volume.Params.x <= 0.0f) return true;   // no noise
		const glm::mat4& box = volume.LocalToWorld;
		const float side = 2.0f * std::min({ glm::length(glm::vec3(box[0])), glm::length(glm::vec3(box[1])), glm::length(glm::vec3(box[2])) });
		const float moved = glm::length(glm::vec3(volume.Noise) - glm::vec3(old.Noise)) / volume.Noise.w;
		return moved < 0.25f * side / static_cast<float>(kVolumeBrick);
	}

	void LocalVolumes::Bake(VkCommandBuffer cmd, VkDescriptorPool pool, VkBuffer buffer, const std::vector<GPUVolume>& volumes) {
		if (!EnsureResources()) return;
		const uint32_t count = std::min(static_cast<uint32_t>(volumes.size()), static_cast<uint32_t>(kMaxVolumes));
		const VkPipelineStageFlags2 readers = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT |
			VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_TRANSFER_BIT;
		if (count == 0) {
			// Nothing to bake: the placeholder only needs to be valid once
			if (!m_Cleared) {
				// (after the readers of the last volumes, when there were some)
				if (!m_Atlas->Begin(cmd)) GpuBarrier(cmd, readers, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
				const VkClearColorValue zero{};
				const VkImageSubresourceRange range{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
				vkCmdClearColorImage(cmd, m_Atlas->GetImage(), VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &range);
				vkCmdFillBuffer(cmd, m_Majorants.Handle, 0, VK_WHOLE_SIZE, 0);
				GpuBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, readers, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
				m_Cleared = true;
				for (Brick& brick : m_Bricks) brick.Baked = false;
			}
			return;
		}
		if (m_Atlas->GetDepth() < kVolumeBrick * kMaxVolumes) return;   // (Prepare was not called)
		std::array<uint32_t, kMaxVolumes> stale;
		uint32_t staleCount = 0;
		for (uint32_t i = 0; i < count; i++)
			if (!IsBaked(i, volumes[i])) stale[staleCount++] = i;
		if (staleCount == 0) return;
		if (!m_Atlas->Begin(cmd)) {
			// The last readers (an earlier view or frame) are done before it is written again
			GpuBarrier(cmd, readers, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT,
				VK_PIPELINE_STAGE_2_TRANSFER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
		}
		for (uint32_t i = 0; i < staleCount; i++) vkCmdFillBuffer(cmd, m_Majorants.Handle, stale[i] * sizeof(uint32_t), sizeof(uint32_t), 0);
		GpuBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
			VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);

		VkDescriptorSet set = VK_NULL_HANDLE;
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &m_SetLayout;
		if (vkAllocateDescriptorSets(VulkanContext::Get().GetDevice(), &alloc, &set) != VK_SUCCESS) return;
		const VkDescriptorBufferInfo source{ buffer, 0, VK_WHOLE_SIZE }, majorants{ m_Majorants.Handle, 0, VK_WHOLE_SIZE };
		const VkDescriptorImageInfo atlas{ VK_NULL_HANDLE, m_Atlas->GetView(), VK_IMAGE_LAYOUT_GENERAL };
		const VkWriteDescriptorSet writes[3] = {
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &source, nullptr },
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &atlas, nullptr, nullptr },
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 2, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &majorants, nullptr },
		};
		vkUpdateDescriptorSets(VulkanContext::Get().GetDevice(), 3, writes, 0, nullptr);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Pipeline);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Layout, 0, 1, &set, 0, nullptr);
		const uint32_t groups = kVolumeBrick / 4;
		for (uint32_t i = 0; i < staleCount; i++) {
			const glm::ivec4 push(static_cast<int>(stale[i]), 0, 0, 0);
			vkCmdPushConstants(cmd, m_Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
			vkCmdDispatch(cmd, groups, groups, groups);
			m_Bricks[stale[i]] = { volumes[stale[i]], true };
		}
		GpuBarrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, readers, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
		m_Cleared = false;   // (the full atlas: a placeholder is never needed again)
	}

}
