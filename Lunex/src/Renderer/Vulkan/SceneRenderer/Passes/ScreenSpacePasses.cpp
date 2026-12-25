#include "stpch.h"
#include "ScenePasses.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/Quality.h"
#include "Renderer/VolumeMedium.h"

#include <algorithm>

namespace Lunex::VulkanScene::Passes {

	namespace {
		// Set 1 of the screen-space layout: normal + roughness, `a`, depth, `b`
		VkDescriptorSet ScreenSpaceSet(const PassContext& pc, VkSampler aSampler, VulkanTexture2D* a, VulkanTexture2D* b) {
			auto& ctx = VulkanContext::Get();
			VkDescriptorSet set = VK_NULL_HANDLE;
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = pc.Frame.Pool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &pc.Pipelines().SSRSetLayout;
			if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
			const VkSampler nearest = ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
			const VkSampler linear = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
			const VkDescriptorImageInfo images[4] = {
				{ nearest, pc.Targets.NormalRough->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
				{ aSampler ? aSampler : linear, a->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
				{ nearest, pc.Targets.Depth->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL },
				{ linear, b->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
			};
			VkWriteDescriptorSet writes[4];
			for (uint32_t i = 0; i < 4; i++)
				writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &images[i], nullptr, nullptr };
			vkUpdateDescriptorSets(ctx.GetDevice(), 4, writes, 0, nullptr);
			return set;
		}

		void BindScreenSpace(const PassContext& pc, VkPipeline pipeline, VkDescriptorSet set) {
			const ScenePipelines& pipes = pc.Pipelines();
			vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
			BindFrameSet(pc, pipes.SSRLayout);
			vkCmdBindDescriptorSets(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.SSRLayout, 1, 1, &set, 0, nullptr);
		}

		float ClipControl() { return VulkanContext::Get().HasDepthClipControl() ? 1.0f : 0.0f; }
	}

	void AmbientOcclusion(PassContext& pc, bool tracedLight) {
		const PostProcessConfig& pp = PostProcessRenderer::GetConfig();
		const ScenePipelines& pipes = pc.Pipelines();
		ViewTargets& vt = pc.Targets;
		const VkCommandBuffer cmd = pc.Cmd;
		vt.EnsureOcclusion();
		const uint32_t W = pc.Width(), H = pc.Height();
		if (!pc.View.PostProcess || !pp.EnableAO || pp.AOIntensity <= 0.0f || !pipes.OcclusionPipe || W < 16 || H < 16) {
			// Nothing hidden
			VkRenderingAttachmentInfo open = Attachment(vt.Occlusion[0].get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true);
			open.clearValue.color = { { 1.0f, 1.0f, 1.0f, 1.0f } };
			vt.Occlusion[0]->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
			BeginPass(cmd, W, H, &open, 1, nullptr);
			vkCmdEndRendering(cmd);
			vt.Occlusion[0]->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			return;
		}
		vt.NormalRough->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Albedo->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		PostMatrixPush push{};
		// (light probes hold the occlusion of everything a cell or more away: only the small creases are left)
		const float intensity = pp.AOIntensity * (tracedLight ? 0.5f : 1.0f);
		push.P.A = glm::vec4(std::max(pp.AORadius, 0.01f), intensity, static_cast<float>(pc.Resources.FrameCounter & 1023), ClipControl());
		const VkSampler nearest = VulkanContext::Get().GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		// mode 0 estimate (A: unused input), 1 blur along B.xy
		auto pass = [&](int mode, VulkanTexture2D* dst, VulkanTexture2D* src, const glm::vec2& direction) {
			if (src) src->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			VkDescriptorSet set = ScreenSpaceSet(pc, nearest, src ? src : vt.Albedo.get(), vt.Albedo.get());
			if (!set) return;
			BeginColorPass(cmd, dst, false);
			BindScreenSpace(pc, pipes.OcclusionPipe, set);
			push.P.Flags.x = mode;
			push.P.B = glm::vec4(direction, 0.0f, 0.0f);
			vkCmdPushConstants(cmd, pipes.SSRLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			dst->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		};
		pass(0, vt.Occlusion[0].get(), nullptr, glm::vec2(0.0f));
		pass(1, vt.Occlusion[1].get(), vt.Occlusion[0].get(), glm::vec2(1.0f, 0.0f));
		pass(1, vt.Occlusion[0].get(), vt.Occlusion[1].get(), glm::vec2(0.0f, 1.0f));
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

	void ScreenSpaceGI(PassContext& pc, const glm::mat4& viewProj, bool tracedLight) {
		const PostProcessConfig& pp = PostProcessRenderer::GetConfig();
		const ScenePipelines& pipes = pc.Pipelines();
		ViewTargets& vt = pc.Targets;
		const uint32_t W = pc.Width(), H = pc.Height();
		if (tracedLight || !pc.View.PostProcess || !pp.EnableSSGI || !pipes.SSGIPipe || !pipes.SSGIApplyPipe || W < 32 || H < 32) {
			vt.GIValid = false;
			return;
		}
		const VkCommandBuffer cmd = pc.Cmd;
		vt.EnsureGI();
		vt.CopyHDRToSceneColor(cmd);
		vt.NormalRough->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Albedo->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		const uint32_t gw = W / 2, gh = H / 2;
		PostMatrixPush push{};
		push.P.A = glm::vec4(std::max(pp.SSGIRadius, 0.1f), pp.SSGIIntensity, static_cast<float>(pc.Resources.FrameCounter & 1023), ClipControl());
		push.P.B = glm::vec4(1.0f / gw, 1.0f / gh, 1.0f, 0.0f);
		push.P.Flags = glm::ivec4(0, std::clamp(Quality::Scaled(pp.SSGIRays, Quality::Get().EffectSamples), 1, 8), vt.GIValid ? 1 : 0, 0);
		push.Matrix = vt.GIPrevViewProj;
		// mode 0 trace, 1 temporal accumulation, 2 a-trous filter step (B.z = step), 3 apply onto the HDR image
		auto pass = [&](int mode, VulkanTexture2D* dst, VulkanTexture2D* a, VulkanTexture2D* b, bool apply) {
			VkDescriptorSet set = ScreenSpaceSet(pc, VK_NULL_HANDLE, a, b);
			if (!set) return;
			BeginColorPass(cmd, dst, !apply);
			BindScreenSpace(pc, apply ? pipes.SSGIApplyPipe : pipes.SSGIPipe, set);
			push.P.Flags.x = mode;
			vkCmdPushConstants(cmd, pipes.SSRLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			dst->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		};
		pass(0, vt.GITrace.get(), vt.Albedo.get(), vt.GetSceneColor().get(), false);
		if (!vt.GIValid) vt.GIHistory[0]->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		pass(1, vt.GIHistory[1].get(), vt.GITrace.get(), vt.GIHistory[0].get(), false);
		std::swap(vt.GIHistory[0], vt.GIHistory[1]);   // [0] = newest
		push.P.B.z = 1.0f;
		pass(2, vt.GITrace.get(), vt.GIHistory[0].get(), vt.Albedo.get(), false);
		push.P.B.z = 2.0f;
		pass(2, vt.GIFilter.get(), vt.GITrace.get(), vt.Albedo.get(), false);
		push.P.B.z = 4.0f;
		pass(2, vt.GITrace.get(), vt.GIFilter.get(), vt.Albedo.get(), false);
		pass(3, vt.HDR.get(), vt.GITrace.get(), vt.Albedo.get(), true);
		vt.GIValid = true;
		vt.GIPrevViewProj = viewProj;
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

	void Volume(PassContext& pc, bool pathTrace, bool localVolumes) {
		const ScenePipelines& pipes = pc.Pipelines();
		const uint32_t W = pc.Width(), H = pc.Height();
		const VolumeMedium& medium = WorldVolume::Get();
		if (pathTrace || !pc.View.PostProcess || (!medium.Enabled && !localVolumes) || !pipes.VolumePipe || !pipes.VolumeApplyPipe || W < 16 || H < 16) return;
		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		vt.EnsureVolume();
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		vt.NormalRough->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		const uint32_t vw = vt.Volume[0]->GetWidth(), vh = vt.Volume[0]->GetHeight();
		PostMatrixPush push{};
		push.P.A = glm::vec4(static_cast<float>(std::clamp(Quality::Scaled(32, Quality::Get().VolumeSteps), 6, 96)), static_cast<float>(pc.Resources.FrameCounter & 1023), 0.0f, ClipControl());
		push.P.B = glm::vec4(1.0f / vw, 1.0f / vh, 0.0f, 0.0f);
		// mode 0 march (A: unused input), 1 blur along B.zw, 2 apply onto the HDR image
		auto pass = [&](int mode, VulkanTexture2D* dst, VulkanTexture2D* src, const glm::vec2& direction) {
			if (src) src->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			VulkanTexture2D* input = src ? src : vt.NormalRough.get();
			VkDescriptorSet set = ScreenSpaceSet(pc, VK_NULL_HANDLE, input, input);
			if (!set) return;
			const bool apply = mode == 2;
			BeginColorPass(cmd, dst, !apply);
			BindScreenSpace(pc, apply ? pipes.VolumeApplyPipe : pipes.VolumePipe, set);
			push.P.Flags.x = mode;
			push.P.B.z = direction.x; push.P.B.w = direction.y;
			vkCmdPushConstants(cmd, pipes.SSRLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			dst->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		};
		pass(0, vt.Volume[0].get(), nullptr, glm::vec2(0.0f));
		pass(1, vt.Volume[1].get(), vt.Volume[0].get(), glm::vec2(1.0f, 0.0f));
		pass(1, vt.Volume[0].get(), vt.Volume[1].get(), glm::vec2(0.0f, 1.0f));
		pass(2, vt.HDR.get(), vt.Volume[0].get(), glm::vec2(0.0f));
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

	void ScreenSpaceReflections(PassContext& pc, bool pathTrace) {
		const PostProcessConfig& pp = PostProcessRenderer::GetConfig();
		const ScenePipelines& pipes = pc.Pipelines();
		const uint32_t W = pc.Width(), H = pc.Height();
		if (pathTrace || !pc.View.PostProcess || !pp.EnableSSR || !pipes.SSRPipe || !pipes.SSRResolvePipe || W < 16 || H < 16) return;
		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		vt.CopyHDRToSceneColor(cmd);
		vt.NormalRough->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Specular->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		const VkSampler nearest = VulkanContext::Get().GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		if (VkDescriptorSet set = ScreenSpaceSet(pc, nearest, vt.Specular.get(), vt.GetSceneColor().get())) {
			// March into the reflection image
			vt.SSR->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
			VkRenderingAttachmentInfo target = Attachment(vt.SSR.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true);
			target.clearValue.color = { { 0.0f, 0.0f, 0.0f, 0.0f } };
			BeginPass(cmd, vt.SSRWidth(), vt.SSRHeight(), &target, 1, nullptr);
			BindScreenSpace(pc, pipes.SSRPipe, set);
			const PostPush push{ glm::vec4(std::max(pp.SSRMaxDistance, 0.1f), std::max(pp.SSRThickness, 0.001f), pp.SSRMaxRoughness, pp.SSRIntensity),
				glm::vec4(0.1f, ClipControl(), 0.0f, 0.0f), {}, glm::ivec4(std::clamp(Quality::Scaled(pp.SSRMaxSteps, Quality::Get().EffectSamples), 8, 256), 0, 0, 0) };
			vkCmdPushConstants(cmd, pipes.SSRLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);

			// Filtered, in place of the ambient reflection in the opaque HDR image
			vt.SSR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			vt.Reflection->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			BeginColorPass(cmd, vt.HDR.get(), false);
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.SSRResolvePipe);
			BindPostSet(pc, PostSet(pc, vt.SSR.get(), vt.Specular.get(), vt.Reflection.get()));
			PushPost(pc, { glm::vec4(1.0f / vt.SSRWidth(), 1.0f / vt.SSRHeight(), 0.0f, 0.0f), {}, {}, {} });
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
		}
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

}
