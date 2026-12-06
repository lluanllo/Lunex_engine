#include "stpch.h"
#include "ScenePasses.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"

#include <algorithm>

namespace Lunex::VulkanScene::Passes {

	namespace {
		constexpr float kLongestBlur = 0.06f;   // of the screen: a camera cut does not smear the whole frame

		VkDescriptorSet MotionSet(const PassContext& pc) {
			auto& ctx = VulkanContext::Get();
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = pc.Frame.Pool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &pc.Pipelines().PostSetLayout;
			VkDescriptorSet set = VK_NULL_HANDLE;
			if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
			const VkSampler linear = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
			const VkSampler nearest = ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
			const ViewTargets& vt = pc.Targets;
			const VkDescriptorImageInfo images[3] = {
				{ linear, vt.HDR->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
				{ nearest, vt.Velocity->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
				{ nearest, vt.Depth->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
			};
			VkWriteDescriptorSet writes[3];
			for (uint32_t i = 0; i < 3; i++)
				writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &images[i], nullptr, nullptr };
			vkUpdateDescriptorSets(ctx.GetDevice(), 3, writes, 0, nullptr);
			return set;
		}
	}

	void MotionBlur(PassContext& pc, const glm::mat4& viewProj, const glm::mat4& prevViewProj, bool meshMotion) {
		const PostProcessConfig& pp = PostProcessRenderer::GetConfig();
		const ScenePipelines& pipes = pc.Pipelines();
		const uint32_t W = pc.Width(), H = pc.Height();
		if (!pc.View.PostProcess || !pp.EnableMotionBlur || pp.MotionBlurShutter <= 0.0f || !pipes.MotionBlurPipe || W < 16 || H < 16) return;
		if (!meshMotion && viewProj == prevViewProj) return;   // only the camera could move, and it did not

		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		if (!vt.Blur) vt.Blur = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(W, H, RHI::TextureFormat::RGBA16F));
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Velocity->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		if (const VkDescriptorSet set = MotionSet(pc)) {
			BeginColorPass(cmd, vt.Blur.get(), false);
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.MotionBlurPipe);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.PostMatrixLayout, 0, 1, &set, 0, nullptr);
			PostMatrixPush push{};
			push.P.A = glm::vec4(1.0f / W, 1.0f / H, std::min(pp.MotionBlurShutter, 1.0f), kLongestBlur);
			push.P.B = glm::vec4(VulkanContext::Get().HasDepthClipControl() ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
			push.P.Flags = glm::ivec4(std::clamp(pp.MotionBlurSamples, 2, 64), meshMotion ? 1 : 0, 0, 0);
			push.Matrix = prevViewProj * glm::inverse(viewProj);
			vkCmdPushConstants(cmd, pipes.PostMatrixLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			std::swap(vt.HDR, vt.Blur);
		}
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	}

}
