#include "stpch.h"
#include "ScenePasses.h"

namespace Lunex::VulkanScene::Passes {

	void Opaque(PassContext& pc, const SceneFrameData& data, const TracedImage* traced, bool pathTrace) {
		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		const VulkanRenderView& view = pc.View;
		for (VulkanTexture2D* t : { vt.HDR.get(), vt.Entity.get(), vt.NormalRough.get(), vt.Specular.get(), vt.Albedo.get() })
			t->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		VkRenderingAttachmentInfo colors[5] = {
			Attachment(vt.HDR.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true),
			Attachment(vt.Entity.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true),
			Attachment(vt.NormalRough.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true),
			Attachment(vt.Specular.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true),
			Attachment(vt.Albedo.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true),
		};
		// HDR alpha = bloom mask: nothing drawn, no bloom
		colors[0].clearValue.color = { { view.Background.r, view.Background.g, view.Background.b, view.PostProcess ? 0.0f : view.Background.a } };
		colors[1].clearValue.color.int32[0] = -1;
		VkRenderingAttachmentInfo depth = Attachment(vt.Depth.get(), VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, true);
		depth.clearValue.depthStencil = { 1.0f, 0 };

		if (traced) {
			// The traced color, entities and depth into the attachments
			BeginPass(cmd, pc.Width(), pc.Height(), colors, 2, &depth);
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pc.Pipelines().PresentPipe);
			BindPostSet(pc, PostSet(pc, traced->Color, traced->Aux));
			PushPost(pc, { glm::vec4(traced->Size, 0.0f, 0.0f), {}, {}, {} });
			DrawFullscreen(cmd);
		}
		else {
			BeginPass(cmd, pc.Width(), pc.Height(), colors, 5, &depth);
			BindFrameSet(pc, pc.Pipelines().Layout);
			if (!pathTrace) DrawMaterialMeshes(pc, data.Draws);
			pc.Stats.Meshes = static_cast<uint32_t>(data.Draws.size() + data.Transparent.size());
			if (view.DrawSky) { vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pc.Pipelines().SkyPipe); DrawFullscreen(cmd); }
		}
		vkCmdEndRendering(cmd);
	}

	void Transparent(PassContext& pc, const std::vector<DrawItem>& transparent, const Packed2D& batches) {
		const bool refraction = !transparent.empty();
		if (!refraction && !batches.HasScene) return;
		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		// (again after SSR: glass refracts the reflections too)
		if (refraction) vt.CopyHDRToSceneColor(cmd);
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		const VkRenderingAttachmentInfo colors[2] = {
			Attachment(vt.HDR.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
			Attachment(vt.Entity.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
		};
		const VkRenderingAttachmentInfo depth = Attachment(vt.Depth.get(), VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, false);
		BeginPass(cmd, pc.Width(), pc.Height(), colors, 2, &depth);
		BindFrameSet(pc, pc.Pipelines().Layout);
		DrawMaterialMeshes(pc, transparent);
		if (batches.HasScene) Draw2D(cmd, pc.Resources, pc.Frame, batches, false, pc.Stats);
		vkCmdEndRendering(cmd);
	}

}
