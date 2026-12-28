#include "stpch.h"
#include "ScenePasses.h"

#include "Renderer/RenderOptions.h"

namespace Lunex::VulkanScene::Passes {

	namespace {
		// Set 1 of the lighting layout: the G-buffer, read with texelFetch (shaders: lib/gbuffer.glsl)
		VkDescriptorSet GBufferSet(const PassContext& pc) {
			auto& ctx = VulkanContext::Get();
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = pc.Frame.Pool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &pc.Pipelines().GBufferSetLayout;
			VkDescriptorSet set = VK_NULL_HANDLE;
			if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
			const VkSampler nearest = ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
			const ViewTargets& vt = pc.Targets;
			constexpr VkImageLayout read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			const VkDescriptorImageInfo images[7] = {
				{ nearest, vt.Emission->GetView(), read },
				{ nearest, vt.NormalRough->GetView(), read },
				{ nearest, vt.Surface->GetView(), read },
				{ nearest, vt.Albedo->GetView(), read },
				{ nearest, vt.Lobes->GetView(), read },
				{ nearest, vt.Depth->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL },
				{ nearest, vt.Occlusion[0]->GetView(), read },
			};
			VkWriteDescriptorSet writes[7];
			for (uint32_t i = 0; i < 7; i++)
				writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &images[i], nullptr, nullptr };
			vkUpdateDescriptorSets(ctx.GetDevice(), 7, writes, 0, nullptr);
			return set;
		}
	}

	void GBuffer(PassContext& pc, const SceneFrameData& data, const DrawLists& lists, bool pathTrace) {
		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		VulkanTexture2D* targets[7] = { vt.Emission.get(), vt.Entity.get(), vt.NormalRough.get(), vt.Surface.get(), vt.Albedo.get(), vt.Lobes.get(), vt.Velocity.get() };
		VkRenderingAttachmentInfo colors[7];
		for (int i = 0; i < 7; i++) {
			targets[i]->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
			colors[i] = Attachment(targets[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true);
		}
		colors[1].clearValue.color.int32[0] = -1;   // no entity
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		VkRenderingAttachmentInfo depth = Attachment(vt.Depth.get(), VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, true);
		depth.clearValue.depthStencil = { 1.0f, 0 };

		BeginPass(cmd, pc.Width(), pc.Height(), colors, 7, &depth);
		BindFrameSet(pc, pc.Pipelines().Layout);
		if (!pathTrace) DrawMaterialMeshes(pc, data.Draws, lists.Opaque);
		pc.Stats.Meshes = static_cast<uint32_t>(data.Draws.size() + data.Transparent.size());
		vkCmdEndRendering(cmd);
		if (pathTrace) vt.Pyramid.Valid = false;   // (no depths of this frame: the next one hides nothing by those of an old one)
		if (pathTrace || !pc.Resources.Clusters.HasCameraWork() || !RenderOptions::Get().ClusterOcclusion) return;
		// With those depths: the clusters that were hidden in the last frame and are not in this one
		pc.Resources.Clusters.CullAgain(pc);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		for (VkRenderingAttachmentInfo& color : colors) color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		depth.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		// (the same images again)
		GpuBarrier(cmd, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
			VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
		BeginPass(cmd, pc.Width(), pc.Height(), colors, 7, &depth);
		BindFrameSet(pc, pc.Pipelines().Layout);
		DrawMaterialClustersAgain(pc, data.Draws, lists.Opaque);
		vkCmdEndRendering(cmd);
	}

	void Lighting(PassContext& pc) {
		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		const VulkanRenderView& view = pc.View;
		ScenePipelines& pipes = pc.Pipelines();
		for (VulkanTexture2D* t : { vt.Emission.get(), vt.NormalRough.get(), vt.Surface.get(), vt.Albedo.get(), vt.Lobes.get(), vt.Occlusion[0].get() })
			t->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		vt.Specular->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		vt.Reflection->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

		VkRenderingAttachmentInfo colors[3] = {
			Attachment(vt.HDR.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true),
			Attachment(vt.Specular.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true),
			Attachment(vt.Reflection.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true),
		};
		// HDR alpha = bloom mask: nothing drawn, no bloom
		colors[0].clearValue.color = { { view.Background.r, view.Background.g, view.Background.b, view.PostProcess ? 0.0f : view.Background.a } };
		VkRenderingAttachmentInfo depth = Attachment(vt.Depth.get(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, false);
		depth.storeOp = VK_ATTACHMENT_STORE_OP_NONE;

		BeginPass(cmd, pc.Width(), pc.Height(), colors, 3, &depth);
		if (const VkDescriptorSet set = GBufferSet(pc)) {
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.GetLighting());
			BindFrameSet(pc, pipes.LightingLayout);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.LightingLayout, 1, 1, &set, 0, nullptr);
			DrawFullscreen(cmd);
		}
		if (view.DrawSky) {
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.SkyPipe);
			BindFrameSet(pc, pipes.Layout);
			DrawFullscreen(cmd);
		}
		vkCmdEndRendering(cmd);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

}
