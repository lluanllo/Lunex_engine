#include "stpch.h"
#include "ScenePasses.h"

#include "Renderer/Quality.h"
#include "Renderer/Sky/SkyState.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Renderer/VolumeMedium.h"

#include <algorithm>

namespace Lunex::VulkanScene::Passes {

	namespace {
		// Set 1 of raster/scene/volume.frag: reach of the fog's columns, `image` (blur, upsample), depth, fog grid (or clouds)
		VkDescriptorSet VolumeSet(const PassContext& pc, VulkanTexture2D* image, bool fog, const Image3D* clouds = nullptr) {
			auto& ctx = VulkanContext::Get();
			const ViewTargets& vt = pc.Targets;
			VkDescriptorSet set = VK_NULL_HANDLE;
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = pc.Frame.Pool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &pc.Pipelines().SSRSetLayout;
			if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
			const VkSampler nearest = ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
			const VkSampler linear = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
			// Without fog (local volumes alone) the shader does not read the grid: any image of the kind
			const VkDescriptorImageInfo images[4] = {
				{ nearest, (fog ? vt.Fog.Reach : vt.NormalRough)->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
				{ linear, (image ? image : vt.NormalRough.get())->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
				{ nearest, vt.Depth->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL },
				{ linear, clouds ? clouds->GetView() : fog ? vt.Fog.Fog->GetView() : pc.Resources.Volumes.GetAtlasView(), VK_IMAGE_LAYOUT_GENERAL },
			};
			VkWriteDescriptorSet writes[4];
			for (uint32_t i = 0; i < 4; i++)
				writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &images[i], nullptr, nullptr };
			vkUpdateDescriptorSets(ctx.GetDevice(), 4, writes, 0, nullptr);
			return set;
		}

		// Slices of the fog grid at the quality level: a multiple of the groups that fill it
		int FogSlices() { return std::clamp((Quality::Scaled(FroxelFog::kSlices, Quality::Get().VolumeSteps) + 2) / 4 * 4, 16, 160); }
	}

	void CloudShadows(PassContext& pc, const SceneFrameData& data) {
		pc.Targets.Depth->Transition(pc.Cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		pc.Resources.Clouds.UpdateShadow(pc.Cmd, pc.Pipelines().Set0Layout, data.Clouds, pc.View.CameraPosition, { pc.Frame.Pool, pc.Frame.Set0, pc.Targets.Depth.get() });
		if (pc.View.ViewID == 0)
			pc.Resources.Clouds.UpdateDome(pc.Cmd, pc.Pipelines().Set0Layout, data.Clouds, pc.View.CameraPosition, { pc.Frame.Pool, pc.Frame.Set0, pc.Targets.Depth.get() });
		pc.Targets.Depth->Transition(pc.Cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

	void Stars(PassContext& pc) {
		const ScenePipelines& pipes = pc.Pipelines();
		ViewTargets& vt = pc.Targets;
		const DaySkyFrame& sky = WorldDaySky::Get();
		if (!sky.Active || !pc.View.DrawSky || !pipes.VolumeApplyPipe) return;
		const VkCommandBuffer cmd = pc.Cmd;
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		vt.NormalRough->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		if (const VkDescriptorSet set = VolumeSet(pc, nullptr, false)) {
			const DaySkySettings& s = sky.Settings;
			const float dark = DaySky::Darkness(sky.State.Sun);
			PostMatrixPush push{};
			push.P.A = glm::vec4(s.Stars * dark, std::fmod(MaterialGraph::GraphTime(), 3600.0f), s.MilkyWay * dark, s.StarAmount);
			push.P.B = glm::vec4(sky.State.Sun, glm::radians(s.SunSize) * 0.5f);
			push.P.C = glm::vec4(sky.State.Moon, glm::radians(s.MoonSize) * 0.5f);
			push.P.Flags.x = 5;
			push.Matrix = glm::mat4(glm::vec4(sky.State.Stars[0], sky.FollowsLight ? 5.0f : s.SunIntensity), glm::vec4(sky.State.Stars[1], dark),
				glm::vec4(sky.State.Stars[2], 0.0f), glm::vec4(s.Air, 0.0f));
			BeginColorPass(cmd, vt.HDR.get(), false);
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.VolumeApplyPipe);
			BindFrameSet(pc, pipes.SSRLayout);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.SSRLayout, 1, 1, &set, 0, nullptr);
			vkCmdPushConstants(cmd, pipes.SSRLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		}
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

	void Clouds(PassContext& pc, const SceneFrameData& data) {
		const ScenePipelines& pipes = pc.Pipelines();
		ViewTargets& vt = pc.Targets;
		if (!data.Clouds.Enabled || !pipes.VolumeApplyPipe || pc.Width() < 16 || pc.Height() < 16) { vt.Clouds.Valid = false; return; }
		const VkCommandBuffer cmd = pc.Cmd;
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		vt.NormalRough->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		const bool ready = pc.Resources.Clouds.Update(cmd, pipes.Set0Layout, vt.Clouds, data.Clouds, pc.Width(), pc.Height(),
			{ pc.Frame.Pool, pc.Frame.Set0, vt.Depth.get(), pc.View.ViewID < kPreviewFirstView });
		const VkDescriptorSet set = ready ? VolumeSet(pc, nullptr, false, vt.Clouds.History[0].get()) : VK_NULL_HANDLE;
		if (set) {
			PostMatrixPush push{};
			push.P.A.w = VulkanContext::Get().HasDepthClipControl() ? 1.0f : 0.0f;
			push.P.Flags.x = 4;
			BeginColorPass(cmd, vt.HDR.get(), false);
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.VolumeApplyPipe);
			BindFrameSet(pc, pipes.SSRLayout);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.SSRLayout, 1, 1, &set, 0, nullptr);
			vkCmdPushConstants(cmd, pipes.SSRLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		}
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

	void Volume(PassContext& pc, const glm::mat4& prevViewProj, bool pathTrace, bool localVolumes) {
		const ScenePipelines& pipes = pc.Pipelines();
		const uint32_t W = pc.Width(), H = pc.Height();
		const VolumeMedium& medium = WorldVolume::Get();
		ViewTargets& vt = pc.Targets;
		const bool draw = !pathTrace && pc.View.PostProcess && (medium.Enabled || localVolumes) && pipes.VolumePipe && pipes.VolumeApplyPipe && W >= 16 && H >= 16;
		if (!draw || !medium.Enabled) vt.Fog.Valid = false;   // (its history would be of another moment)
		if (!draw) return;
		const VkCommandBuffer cmd = pc.Cmd;
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		vt.NormalRough->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		const bool fog = medium.Enabled && pc.Resources.Fog.Update(cmd, pipes.Set0Layout, vt.Fog, FogSlices(),
			{ pc.Frame.Pool, pc.Frame.Set0, vt.Depth.get(), prevViewProj, pc.View.ViewID < kPreviewFirstView, medium.Distance });

		enum Mode { March, Blur, Upsample, FogAlone };
		PostMatrixPush push{};
		push.P.A = glm::vec4(0.0f, static_cast<float>(pc.Resources.FrameCounter & 1023), 0.0f, VulkanContext::Get().HasDepthClipControl() ? 1.0f : 0.0f);
		push.P.C = glm::vec4(vt.Fog.Size);
		auto pass = [&](Mode mode, VulkanTexture2D* dst, VulkanTexture2D* src, const glm::vec2& direction) {
			if (src) src->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			VkDescriptorSet set = VolumeSet(pc, src, fog);
			if (!set) return;
			const bool apply = mode == Upsample || mode == FogAlone;
			BeginColorPass(cmd, dst, !apply);
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, apply ? pipes.VolumeApplyPipe : pipes.VolumePipe);
			BindFrameSet(pc, pipes.SSRLayout);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.SSRLayout, 1, 1, &set, 0, nullptr);
			push.P.Flags.x = mode;
			push.P.B.z = direction.x; push.P.B.w = direction.y;
			vkCmdPushConstants(cmd, pipes.SSRLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			dst->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		};
		if (localVolumes) {
			vt.EnsureVolume();
			push.P.B = glm::vec4(1.0f / vt.Volume[0]->GetWidth(), 1.0f / vt.Volume[0]->GetHeight(), 0.0f, 0.0f);
			pass(March, vt.Volume[0].get(), nullptr, glm::vec2(0.0f));
			pass(Blur, vt.Volume[1].get(), vt.Volume[0].get(), glm::vec2(1.0f, 0.0f));
			pass(Blur, vt.Volume[0].get(), vt.Volume[1].get(), glm::vec2(0.0f, 1.0f));
			pass(Upsample, vt.HDR.get(), vt.Volume[0].get(), glm::vec2(0.0f));
		}
		else if (fog) pass(FogAlone, vt.HDR.get(), nullptr, glm::vec2(0.0f));
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

}
