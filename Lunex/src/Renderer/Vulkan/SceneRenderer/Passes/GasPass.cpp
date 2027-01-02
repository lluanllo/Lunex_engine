#include "stpch.h"
#include "ScenePasses.h"

namespace Lunex::VulkanScene::Passes {

	void Water(PassContext& pc, const SceneFrameData& data, bool traced) { pc.Resources.Water.Draw(pc, data, traced); }

	void Liquids(PassContext& pc, SceneFrameData& data) {
		if (pc.Resources.Liquids.Update(pc, data.Liquids)) pc.Resources.Liquids.Draw(pc);
	}

	void Gas(PassContext& pc, SceneFrameData& data) {
		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		if (!data.Gas.empty()) vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		if (pc.Resources.Gas.Update(pc, data.Gas)) {
			BeginColorPass(cmd, vt.HDR.get(), false);
			pc.Resources.Gas.Draw(pc);
			vkCmdEndRendering(cmd);
			vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		}
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
	}

}
