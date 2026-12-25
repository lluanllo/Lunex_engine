#include "stpch.h"
#include "EyeMeter.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ViewTargets.h"
#include "Log/Log.h"

#include <algorithm>
#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		// raster/post/eye_histogram.comp
		struct EyePush { glm::ivec2 Samples; float MinStop, MaxStop; };
		constexpr uint32_t kPixelsPerSample = 4, kGroup = 16;
		constexpr VkDeviceSize kSize = EyeAdaptation::kBins * sizeof(uint32_t);
	}

	bool EyeMeter::EnsurePipeline() {
		if (m_Pipeline) return true;
		if (m_Failed) return false;
		const VkDescriptorSetLayoutBinding b[2] = {
			{ 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr },
			{ 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr },
		};
		m_SetLayout = CreateSetLayout(b, 2);
		m_Layout = CreatePipelineLayout({ m_SetLayout }, sizeof(EyePush), VK_SHADER_STAGE_COMPUTE_BIT);
		const char* file = "post/eye_histogram.comp";
		if (VkShaderModule cs = CompileModule(RasterShaderSource(file), ShaderStage::Compute, file, { "COMPUTE" })) {
			m_Pipeline = CreateComputePipeline(cs, m_Layout);
			DestroyModule(cs);
		}
		m_Failed = !m_Pipeline;
		if (m_Failed) LNX_LOG_ERROR("Eye adaptation: no pipeline for {0}, the exposure stays fixed", file);
		return !m_Failed;
	}

	float EyeMeter::Look(ViewTargets& vt, FrameResources& fr, const void* scene, bool on) {
		ViewEye& v = vt.Eye;
		const auto now = std::chrono::steady_clock::now();
		const float seconds = std::chrono::duration<float>(now - v.Last).count();
		v.Last = now;
		if (!on || v.Scene != scene) {
			v.Eye.Reset();
			v.Scene = on ? scene : nullptr;
			for (FrameResources& f : vt.Frames) f.EyePending = false;   // (of the scene before)
		}
		if (fr.EyePending) {
			fr.EyePending = false;
			uint32_t bins[EyeAdaptation::kBins];
			std::memcpy(bins, fr.EyeReadback.Memory.Mapped, kSize);
			const PostProcessConfig& pp = PostProcessRenderer::GetConfig();
			// (a frame that took long, such as a load, is not time spent looking)
			v.Eye.Step({ pp.EyeAmount, pp.EyeDarkStops, pp.EyeBrightStops, pp.EyeSpeedToLight, pp.EyeSpeedToDark }, bins, std::min(seconds, 0.1f));
		}
		return v.Eye.Exposure();
	}

	void EyeMeter::Count(VkCommandBuffer cmd, ViewTargets& vt, FrameResources& fr) {
		if (!EnsurePipeline()) return;
		ViewEye& v = vt.Eye;
		if (!v.Bins.Handle) v.Bins = CreateBuffer(kSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		if (!fr.EyeReadback.Handle) fr.EyeReadback = CreateHostBuffer(kSize, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
		if (!v.Bins.Handle || !fr.EyeReadback.Handle) return;

		auto& ctx = VulkanContext::Get();
		VkDescriptorSet set = VK_NULL_HANDLE;
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = fr.Pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &m_SetLayout;
		if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return;
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		const VkDescriptorImageInfo image{ ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE),
			vt.HDR->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
		const VkDescriptorBufferInfo buffer{ v.Bins.Handle, 0, kSize };
		const VkWriteDescriptorSet writes[2] = {
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &image, nullptr, nullptr },
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffer, nullptr },
		};
		vkUpdateDescriptorSets(ctx.GetDevice(), 2, writes, 0, nullptr);

		// (the frame before copies out of the same histogram)
		constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, kTransfer = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
		constexpr VkAccessFlags2 kShader = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;
		GpuBarrier(cmd, kTransfer, VK_ACCESS_2_TRANSFER_READ_BIT, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT);
		vkCmdFillBuffer(cmd, v.Bins.Handle, 0, kSize, 0);
		GpuBarrier(cmd, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute, kShader);
		const uint32_t w = (vt.Width + kPixelsPerSample - 1) / kPixelsPerSample, h = (vt.Height + kPixelsPerSample - 1) / kPixelsPerSample;
		const EyePush push{ { static_cast<int>(w), static_cast<int>(h) }, EyeAdaptation::kMinStop, EyeAdaptation::kMaxStop };
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Pipeline);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Layout, 0, 1, &set, 0, nullptr);
		vkCmdPushConstants(cmd, m_Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
		vkCmdDispatch(cmd, (w + kGroup - 1) / kGroup, (h + kGroup - 1) / kGroup, 1);
		GpuBarrier(cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kTransfer, VK_ACCESS_2_TRANSFER_READ_BIT);
		const VkBufferCopy copy{ 0, 0, kSize };
		vkCmdCopyBuffer(cmd, v.Bins.Handle, fr.EyeReadback.Handle, 1, &copy);
		GpuBarrier(cmd, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
		fr.EyePending = true;
	}

}
