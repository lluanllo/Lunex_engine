#include "stpch.h"
#include "ScenePasses.h"

namespace Lunex::VulkanScene::Passes {

	void PresentTraced(PassContext& pc, const TracedImage& traced) {
		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		vt.Entity->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		const VulkanRenderView& view = pc.View;
		VkRenderingAttachmentInfo colors[2] = {
			Attachment(vt.HDR.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true),
			Attachment(vt.Entity.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true),
		};
		colors[0].clearValue.color = { { view.Background.r, view.Background.g, view.Background.b, view.PostProcess ? 0.0f : view.Background.a } };
		colors[1].clearValue.color.int32[0] = -1;
		VkRenderingAttachmentInfo depth = Attachment(vt.Depth.get(), VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, true);
		depth.clearValue.depthStencil = { 1.0f, 0 };
		// The traced color, entities and depth into the attachments (every pixel written)
		BeginPass(cmd, pc.Width(), pc.Height(), colors, 2, &depth);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pc.Pipelines().PresentPipe);
		BindPostSet(pc, PostSet(pc, traced.Color, traced.Aux));
		PushPost(pc, { glm::vec4(traced.Size, 0.0f, 0.0f), {}, {}, {} });
		DrawFullscreen(cmd);
		vkCmdEndRendering(cmd);
	}

	void Transparent(PassContext& pc, const std::vector<DrawItem>& transparent, const DrawLists& lists, const Packed2D& batches, const glm::mat4& viewProjection) {
		const bool refraction = !transparent.empty();
		if (!refraction && !batches.HasScene) return;
		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		// (again after SSR: glass refracts the reflections too)
		if (refraction) vt.CopyHDRToSceneColor(cmd);
		vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		vt.Entity->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
		const VkRenderingAttachmentInfo colors[2] = {
			Attachment(vt.HDR.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
			Attachment(vt.Entity.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
		};
		const VkRenderingAttachmentInfo depth = Attachment(vt.Depth.get(), VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, false);
		BeginPass(cmd, pc.Width(), pc.Height(), colors, 2, &depth);
		BindFrameSet(pc, pc.Pipelines().Layout);
		DrawMaterialMeshes(pc, transparent, lists.Transparent);
		if (batches.HasScene) Draw2D(cmd, pc.Resources, pc.Frame, batches, false, &viewProjection, pc.Stats);
		vkCmdEndRendering(cmd);
	}

}
