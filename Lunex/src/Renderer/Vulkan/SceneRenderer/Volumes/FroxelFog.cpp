#include "stpch.h"
#include "FroxelFog.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Log/Log.h"

#include <algorithm>

namespace Lunex::VulkanScene {

	namespace {
		// raster/volume/fog_common.glsl
		struct FogPush { glm::ivec4 Grid, Info; glm::mat4 PrevInvViewProj; };

		constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
		constexpr VkAccessFlags2 kRead = VK_ACCESS_2_SHADER_READ_BIT, kWrite = VK_ACCESS_2_SHADER_WRITE_BIT;
	}

	bool FroxelFog::EnsurePipelines(VkDescriptorSetLayout frameLayout) {
		if (m_Pipelines[Integrate]) return true;
		if (m_Failed) return false;
		m_Failed = true;   // until everything below exists
		VkDescriptorSetLayoutBinding b[5];
		for (uint32_t i = 0; i < 5; i++)
			b[i] = { i, i < 3 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
		m_SetLayout = CreateSetLayout(b, 5);
		m_Layout = CreatePipelineLayout({ frameLayout, m_SetLayout }, sizeof(FogPush), VK_SHADER_STAGE_COMPUTE_BIT);
		const char* files[kSteps] = { "volume/fog_reach.comp", "volume/fog_light.comp", "volume/fog_history.comp", "volume/fog_integrate.comp" };
		VkPipeline pipelines[kSteps] = {};
		for (int i = 0; i < kSteps; i++) {
			VkShaderModule cs = CompileModule(RasterShaderSource(files[i]), ShaderStage::Compute, files[i], { "COMPUTE" });
			if (cs) { pipelines[i] = CreateComputePipeline(cs, m_Layout); DestroyModule(cs); }
			if (!pipelines[i]) { LNX_LOG_ERROR("Fog grid: no pipeline for {0}, the World Volume is not drawn", files[i]); return false; }
		}
		std::copy(std::begin(pipelines), std::end(pipelines), m_Pipelines);
		m_Failed = false;
		return true;
	}

	bool FroxelFog::EnsureImages(FogGrid& grid, uint32_t width, uint32_t height, int slices) {
		const uint32_t side = std::max(kColumnPixels, (height + kMaxRows - 1) / kMaxRows);
		const uint32_t cols = (width + side - 1) / side, rows = (height + side - 1) / side;
		const glm::ivec4 size(static_cast<int>(cols), static_cast<int>(rows), slices, static_cast<int>(side));
		if (grid.Size == size) return grid.Fog != nullptr;
		grid = {};
		grid.Size = size;
		RHI::TextureDesc reach = RHI::TextureDesc::RenderTarget(cols, rows, RHI::TextureFormat::R32F);
		reach.IsStorage = true;
		grid.Reach = CreateRef<VulkanTexture2D>(reach);
		const uint32_t depth = static_cast<uint32_t>(slices);
		for (auto* image : { &grid.History[0], &grid.History[1], &grid.Fog })
			if (!(*image = Image3D::Create(cols, rows, depth))) { grid.Fog.reset(); LNX_LOG_ERROR("Fog grid: no images"); return false; }
		return true;
	}

	VkDescriptorSet FroxelFog::MakeSet(const FogGrid& grid, const FogGridInput& in) const {
		auto& ctx = VulkanContext::Get();
		VkDescriptorSet set = VK_NULL_HANDLE;
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = in.Pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &m_SetLayout;
		if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
		const VkSampler nearest = ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		const VkSampler linear = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		const VkDescriptorImageInfo images[5] = {
			{ VK_NULL_HANDLE, grid.Reach->GetView(), VK_IMAGE_LAYOUT_GENERAL },
			{ VK_NULL_HANDLE, grid.Fog->GetView(), VK_IMAGE_LAYOUT_GENERAL },
			{ VK_NULL_HANDLE, grid.History[1]->GetView(), VK_IMAGE_LAYOUT_GENERAL },
			{ linear, grid.History[0]->GetView(), VK_IMAGE_LAYOUT_GENERAL },
			{ nearest, in.Depth->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL },
		};
		VkWriteDescriptorSet writes[5];
		for (uint32_t i = 0; i < 5; i++)
			writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1,
				i < 3 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &images[i], nullptr, nullptr };
		vkUpdateDescriptorSets(ctx.GetDevice(), 5, writes, 0, nullptr);
		return set;
	}

	bool FroxelFog::Update(VkCommandBuffer cmd, VkDescriptorSetLayout frameLayout, FogGrid& grid, int slices, const FogGridInput& in) {
		if (!EnsurePipelines(frameLayout) || !EnsureImages(grid, in.Depth->GetWidth(), in.Depth->GetHeight(), slices)) return false;
		// This frame reads History[0] and writes History[1]; the integration reads what was just written, so the set is
		// made again with them swapped
		const VkDescriptorSet sample = MakeSet(grid, in);
		std::swap(grid.History[0], grid.History[1]);
		const VkDescriptorSet integrate = MakeSet(grid, in);
		if (!sample || !integrate) { grid.Valid = false; return false; }

		// The last frame's readers and writers are done with the images
		for (Image3D* image : { grid.History[0].get(), grid.History[1].get(), grid.Fog.get() }) image->Begin(cmd);
		grid.Reach->Transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
		GpuBarrier(cmd, kCompute | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, kRead | kWrite, kCompute, kRead | kWrite);

		FogPush push{};
		push.Grid = grid.Size;
		push.Info = glm::ivec4(static_cast<int>(grid.Frame++ & 1023), VulkanContext::Get().HasDepthClipControl() ? 1 : 0,
			in.KeepHistory && grid.Valid && grid.Distance == in.Distance ? 1 : 0, 0);
		push.PrevInvViewProj = glm::inverse(in.PrevViewProj);
		vkCmdPushConstants(cmd, m_Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
		auto run = [&](Step step, uint32_t side, uint32_t deep) {
			const VkDescriptorSet sets[2] = { in.FrameSet, step == Integrate ? integrate : sample };
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Pipelines[step]);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Layout, 0, 2, sets, 0, nullptr);
			vkCmdDispatch(cmd, (grid.Size.x + side - 1) / side, (grid.Size.y + side - 1) / side, deep ? (grid.Size.z + deep - 1) / deep : 1);
			// (the integration writes over the samples the history step just read)
			GpuBarrier(cmd, kCompute, kRead | kWrite, kCompute | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, kRead | kWrite);
		};
		run(Reach, 8, 0);
		run(Light, 4, 4);
		run(History, 4, 4);
		run(Integrate, 8, 0);
		grid.Reach->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		grid.Valid = true;
		grid.Distance = in.Distance;
		return true;
	}

}
