#include "stpch.h"
#include "ScenePasses.h"

namespace Lunex::VulkanScene::Passes {

	void SmokeShadows(PassContext& pc, const SceneFrameData& data) {
		VulkanTexture2D* const map = pc.Resources.Smoke.GetMap();
		if (!pc.Resources.Smoke.IsInUse()) { map->Transition(pc.Cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); return; }
		BeginColorPass(pc.Cmd, map, true);
		pc.Resources.Gas.DrawShadow(pc, data.Gas);
		pc.Resources.Liquids.DrawShadow(pc, data.Liquids);
		pc.Resources.Particles.DrawShadow(pc, data.Emitters);
		vkCmdEndRendering(pc.Cmd);
		map->Transition(pc.Cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	}

	void Particles(PassContext& pc, const SceneFrameData& data) {
		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		if (!data.Emitters.empty()) vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		if (pc.Resources.Particles.Update(pc, data.Emitters, data.Fields)) {
			vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
			vt.Entity->Transition(cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
			const VkRenderingAttachmentInfo colors[2] = {
				Attachment(vt.HDR.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
				Attachment(vt.Entity.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
			};
			// (tested and read by the sprites at the same time: their soft edges)
			VkRenderingAttachmentInfo depth = Attachment(vt.Depth.get(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, false);
			depth.storeOp = VK_ATTACHMENT_STORE_OP_NONE;
			BeginPass(cmd, pc.Width(), pc.Height(), colors, 2, &depth);
			pc.Resources.Particles.Draw(pc);
			vkCmdEndRendering(cmd);
		}
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

}
